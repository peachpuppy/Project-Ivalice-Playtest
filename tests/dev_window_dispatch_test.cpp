#include "dev_dispatch_view.hpp"
#include "open_parts_fixture.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

using namespace viewer_dispatch;

static bool test_owner(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        const auto off=address-0x02000000u;
        for(unsigned i=0;i<4;++i)ram[off+i]=static_cast<uint8_t>(value>>(8*i));
    };
    const auto page=[&]{return read_state({ram.data()}).page;};
    const auto node=[&](unsigned i,uint32_t type,uint32_t command){
        const uint32_t address=0x02290000u+0x100*i;
        word(0x02130fc8u+4*i,address);word(address,type);word(address+0x7c,command);word(address+0x78,7);
    };
    word(0x0212ee24,0x00090002);set_open_part_count(word,2);
    node(0,0x02135158,0);node(1,0x020deb14,0x63);
    if(page()!=Page::none)return false;
    word(0x0212ee24,0x000c0002);
    if(page()!=Page::leader)return false;
    node(2,0x0213d3dc,0);set_open_part_count(word,3);
    if(page()!=Page::slide)return false;
    constexpr uint32_t buttons[]={0x11,6,1,2,0x12};
    for(unsigned i=0;i<5;++i)node(i+1,0x020deb14,buttons[i]);
    set_open_part_count(word,6);
    if(page()!=Page::place)return false;
    // A button is found wherever it stands in the game's list: here the one that picks a unit up (4).
    move_open_part(word, 0x02290300, 3, 13);
    if (page() != Page::place) return false;
    word(0x02290300 + 0x7c, 4);
    if (page() != Page::browse) return false;
    move_open_part(word, 0x02290300, 13, 3);
    word(0x02290300 + 0x7c, buttons[2]);
    // Browsing a unit for placement: A reads Place Unit (4), R Swap Units (5).
    node(3,0x020deb14,4);node(2,0x020deb14,5); // RAM: {4,2,0x11,0x12,5}
    if(page()!=Page::browse)return false;
    node(3,0x020deb14,1);node(2,0x020deb14,6);
    // A native Yes/No question over the field (spare RAM, build 18): the
    // formation's own window, mode 0x16, 51,64 153x56, owning input.
    constexpr uint32_t manager=0x022a0000,window=0x022b0000;
    word(0x021299ec,manager);word(manager,window);word(window,0);word(window+4,0);
    word(window+0x274,window);word(window+0x270,0x16);word(window+0x10,0x00400033);word(window+0x14,0x00380099);
    word(0x021299f0,window);
    {const auto s=read_state({ram.data()});
     if(s.page!=Page::question || s.box.x!=51 || s.box.y!=64 || s.box.w!=153 || s.box.h!=56)return false;}
    word(window+0x270,0x56);if(page()!=Page::question)return false; // closing in place
    word(window+0x270,0x50);if(page()!=Page::question)return false; // closed, still owning input
    word(window+0x270,0x1066);if(page()!=Page::original)return false; // another kind of window
    word(window+0x270,0x16);word(window+0x10,0x00400004);if(page()!=Page::original)return false; // not over the field
    word(0x021299f0,0);word(window+0x10,0x00400033);
    if(page()!=Page::place)return false;
    // The same window while it opens: a control of its own, but no owner yet.
    node(6,0x020e2588,0);set_open_part_count(word,7);word(window+0x270,0x06);
    {const auto s=read_state({ram.data()});if(s.page!=Page::question || !(s.box==Rect{51,64,153,56}))return false;}
    word(window+0x10,0x00400004);if(page()!=Page::original)return false;
    word(window+0x10,0x00400033);word(window+0x270,0x16);set_open_part_count(word,6);
    // The five controls in every state of a visit (spare RAM, 10530-11258): nobody under the
    // cursor, picking, the cursor on a placed unit, picking for its tile.
    for(const auto& set:{std::array<uint32_t,5>{0x11,6,1,2,0x12},{0x11,5,4,2,0x12},{0x11,6,1,2,0x13},{0x11,5,4,2,0x13}}){
        for(unsigned i=0;i<5;++i)node(i+1,0x020deb14,set[i]);
        if(page()!=(set[1]==6 && set[4]==0x12?Page::place:Page::browse))return false;
    }
    node(5,0x020deb14,0x77); // an unknown control
    if(page()!=Page::original)return false;
    const auto prompt=[&]{return read_state({ram.data()}).prompt;};
    // Party, extra button, unrelated question, recall, invalid owner and size.
    node(1,0x020deb14,0x11);node(2,0x020deb14,0x61);set_open_part_count(word,3);
    if(prompt()!=Prompt::party)return false;
    // Controls of the placement page stay in the list behind it (RAM 11065-11898).
    node(3,0x020deb14,1);set_open_part_count(word,4);if(prompt()!=Prompt::party)return false;
    node(4,0x020deb14,2);node(5,0x020deb14,0x13);set_open_part_count(word,6);if(prompt()!=Prompt::party)return false;
    // Placing again with that party (RAM 12801-12980): its button fades (0x107), stays in the list hidden (3), and
    // the page in front is the placement, from the first picture without a control of its own.
    const auto state=[&](unsigned i,uint32_t v){word(0x02290000u+0x100*i+0x78,v);};
    node(3,0x020deb14,1);state(1,3);state(2,0x107);state(3,3);set_open_part_count(word,4);if(prompt()!=Prompt::party)return false;
    state(2,3);if(page()!=Page::place || prompt()!=Prompt::none)return false;
    node(4,0x020deb14,2);node(5,0x020deb14,0x13);set_open_part_count(word,6);if(page()!=Page::browse)return false;
    node(2,0x020deb14,6);node(5,0x020deb14,0x12);if(page()!=Page::place)return false;
    node(2,0x020deb14,0x61);node(5,0x020deb14,0x13);if(prompt()!=Prompt::party)return false; // shown again: the party page
    node(3,0x020deb14,0x77);if(prompt()!=Prompt::none)return false;
    set_open_part_count(word,4);
    node(3,0x020e2588,0);word(0x021299f0,window);
    word(window+0x10,0x00440042);word(window+0x14,0x0038007c);
    if(prompt()!=Prompt::none)return false;
    word(window+0x270,0x76);
    if(prompt()!=Prompt::question || !(read_state({ram.data()}).box==Rect{66,68,124,56}))return false;
    word(window+0x10,0x0044004d);word(window+0x14,0x00380066); // "Dispatch this party?" is narrower
    if(prompt()!=Prompt::question || !(read_state({ram.data()}).box==Rect{77,68,102,56}))return false;
    word(window+0x10,0x0044004a);if(prompt()!=Prompt::none)return false; // not centred: another window
    word(window+0x10,0x00440042);word(window+0x14,0x0038007c);
    word(window+0x270,0x70);if(page()!=Page::slide)return false;
    // Opening, and complete for a few pictures before it owns input.
    word(0x021299f0,0);word(window+0x270,0x66);
    if(prompt()!=Prompt::question || !(read_state({ram.data()}).box==Rect{66,68,124,56}))return false;
    word(window+0x10,0x0044004a);if(prompt()!=Prompt::none)return false;
    word(window+0x10,0x00440042);
    word(window+0x270,0);if(page()!=Page::slide)return false;
    word(0x021299f0,window);word(window+0x270,0x76);
    word(window+0x274,0);if(prompt()!=Prompt::none)return false;
    word(window+0x274,window);word(window+0x14,0x0028007c);
    if(prompt()!=Prompt::none)return false;
    word(0x021299f0,0);
    if(prompt()!=Prompt::none)return false;
    // "Dispatching party. Days remaining: 4" (memory 11093-11100): a message without answers.
    constexpr uint32_t place_82_76 = 0x004c0052, size_92x40 = 0x0028005c, place_80_76 = 0x004c0050;
    word(window+0x10,place_82_76);word(window+0x14,size_92x40);
    word(window+0x270,message_shown);
    if(prompt()!=Prompt::party_message || !(read_state({ram.data()}).box==Rect{82,76,92,40}))return false;
    word(window+0x10,place_80_76);if(prompt()!=Prompt::none)return false; // not centred: another window
    word(window+0x10,place_82_76);
    word(window+0x270,message_closed);if(page()!=Page::slide)return false;
    word(window+0x270,0);if(page()!=Page::slide)return false;
    // "Once a dispatch party has been assembled..." over the party page.
    node(4,0x0213d3dc,0);set_open_part_count(word,5);
    word(window+0x270,0x106);word(window+0x10,0x00440007);word(window+0x14,0x003800f2);
    if(prompt()!=Prompt::party_tip || !(read_state({ram.data()}).box==Rect{7,68,242,56}))return false;
    word(window+0x270,0x100);if(page()!=Page::slide)return false;
    // In French the same instruction has two lines, so its window is lower and starts further down.
    word(window + 0x270, 0x106);
    word(window + 0x10, 0x004c0015);
    word(window + 0x14, 0x002800d5);
    if (prompt() != Prompt::party_tip || !(read_state({ram.data()}).box == Rect{21, 76, 213, 40})) return false;
    word(window + 0x270, 0x100);
    if (page() != Page::slide) return false;
    word(window + 0x270, 0x106);
    word(window + 0x10, 0x005a0015);
    if (prompt() != Prompt::none) return false; // not in the middle: another window
    word(window+0x270,0);if(page()!=Page::slide)return false;
    set_open_part_count(word,4);
    // The instructions have no active question pointer.
    node(1,0x020deb14,0x63);node(2,0x0213d3dc,0);
    word(window+0x270,0x106);word(window+0x10,0x004c0008);word(window+0x14,0x002800f0);
    if(prompt()!=Prompt::leader_tip)return false;
    word(window+4,window);if(prompt()!=Prompt::none)return false;
    word(window+4,0);word(0x021299f0,window);
    if(prompt()!=Prompt::none)return false;
    word(0x021299f0,0);node(4,0x020deb14,0x61);set_open_part_count(word,5);
    if(prompt()!=Prompt::placement_tip)return false; // the button tells the pages apart, the window's size does not
    word(window+0x10,0x00440011);word(window+0x14,0x003800dd); // French: three lines
    if(prompt()!=Prompt::placement_tip || !(read_state({ram.data()}).box==Rect{17,68,221,56}))return false;
    word(window+0x10,0x005a0011);if(prompt()!=Prompt::none)return false; // not in the middle: another window
    word(window+0x10,0x004c0006);word(window+0x14,0x002800f3);
    if(prompt()!=Prompt::placement_tip)return false;
    // In the game the party page's button is hidden here (+0x78 is 3): still these instructions, and the slide after them.
    state(4,3);if(prompt()!=Prompt::placement_tip)return false;
    word(window+0x270,0x100);if(page()!=Page::slide)return false;
    word(window+0x270,0x106);state(4,7);
    word(window+0x270,0x100);if(page()!=Page::slide)return false;
    word(window+0x270,0x106);
    node(2,0x020e2588,0);if(prompt()!=Prompt::none)return false;
    node(2,0x0213d3dc,0);node(0,0x020e40bc,0);
    if(page()!=Page::none || prompt()!=Prompt::none)return false;
    node(0,0x02135158,0);
    word(0x0212ee24,0x00090003);
    return page()==Page::none;
}

// The page without a party after other pages were open (Linux, build 10, menu-au1t.bin, Dec 22): the lists of controls as
// recorded, {command, flags}. The formation's record tells it from the party page, not the button.
static bool test_leftovers(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)ram[address-0x02000000u+i]=static_cast<uint8_t>(value>>(8*i));
    };
    constexpr uint32_t formation=0x02290000,window=0x022b0000;
    using Buttons=std::vector<std::pair<uint32_t,uint32_t>>;
    const auto state=[&](uint32_t step,uint32_t party_size,const Buttons& buttons,std::initializer_list<uint32_t> others={}){
        word(0x0212ee24,0x000c0002);word(0x02130fc8,formation);word(formation,0x02135158);word(formation+0x78,7);
        word(formation+0x7c,step);word(formation+0xd0,0x100+party_size);
        uint32_t n=1;
        const auto add=[&](uint32_t type,uint32_t command,uint32_t flags){
            const uint32_t node=formation+0x100*n;
            word(0x02130fc8+4*n++,node);word(node,type);word(node+0x7c,command);word(node+0x78,flags);
        };
        for(const auto& b:buttons)add(0x020deb14,b.first,b.second);
        for(const auto type:others)add(type,0,7);
        set_open_part_count(word,n);
        return read_state({ram.data()});
    };
    const auto leader=[&](const Reading& s){return s.page==Page::leader && s.prompt==Prompt::none;};
    // 4878 the first visit; 5280 after a look at the Clan Trials.
    if(!leader(state(5,false,{{0x63,3}})) || !leader(state(5,false,{{0x61,7}})))return false;
    // 5233, 5239 and 5412: back from the placement page, coming in and at rest.
    if(!leader(state(0x70004,false,{{0x11,3},{0x61,0x107}})) || !leader(state(0x70004,false,{{0x11,3},{0x61,7}})) ||
       !leader(state(0x70005,false,{{0x11,3},{0x61,7}})))return false;
    // 5253 and 5446: the same buttons with a party confirmed are the party page. 6080: "Use original party."
    if(state(0x70004,true,{{0x11,3},{0x61,7},{1,3}}).prompt!=Prompt::party ||
       state(0x70005,true,{{0x11,3},{0x61,7},{1,3}}).prompt!=Prompt::party)return false;
    // The confirmed party has one to six units, and it is the same page with each number.
    for (uint32_t party_size = 1; party_size <= 6; ++party_size) {
        const Buttons party_buttons{{0x11, 3}, {0x61, 7}, {1, 3}};
        if (state(0x70005, party_size, party_buttons).prompt != Prompt::party) return false;
    }
    // 5642: placing again with that party. 5244: its page before the button is there.
    if(state(0x70003,true,{{0x11,3},{0x61,3},{1,7},{2,7},{0x13,7}}).page!=Page::browse)return false;
    // 12808: placing again as well, and Remove Unit is hidden: no unit is picked.
    if (state(0x70003, 4, {{0x11, 7}, {0x61, 3}, {2, 3}, {0x13, 3}}).page != Page::place) return false;
    // 5413-5429: leaving for the placement page a second time, the button fading out, then hidden. 5448 and 5221: that page.
    if(!leader(state(0x70008,false,{{0x11,3},{0x61,0x107}})) || state(0x70008,true,{{0x11,3},{0x61,0x107},{1,3}}).prompt!=Prompt::party)return false;
    if(state(0x70008,false,{{0x11,3},{0x61,3}}).page!=Page::place ||
       state(0x70003,false,{{0x11,7},{6,7},{1,7},{2,7},{0x12,7}}).page!=Page::place)return false;
    // A control in use that is not this page's, or a step that is not, changes nothing.
    if(leader(state(5,false,{{1,7},{0x61,7}})) || leader(state(3,false,{{0x61,7}})) || leader(state(6,false,{{0x61,7}})))return false;
    // The first visit's instructions over this page with the Clan Trials seen before.
    word(0x021299ec,0x022a0000);word(0x022a0000,window);word(window+0x274,window);word(window+0x270,0x106);
    word(window+0x10,0x004c0008);word(window+0x14,0x002800f0);
    if(state(5,false,{{0x63,3}},{0x0213d3dc,0x020e2588}).prompt!=Prompt::leader_tip ||
       state(5,false,{{0x61,7}},{0x0213d3dc,0x020e2588}).prompt!=Prompt::leader_tip)return false;
    word(window+0x270,0x100);
    if(state(5,false,{{0x61,7}},{0x0213d3dc,0x020e2588}).page!=Page::slide)return false;
    // "Call back dispatch party?": opening (0x66), open (0x76), answered (0x70, then no window), 4887-5013 and 5421-5582.
    word(window+0x10,0x00440042);word(window+0x14,0x0038007c);
    for(const Buttons& b:{Buttons{{0x63,3}},Buttons{{0x11,3},{0x61,7}},Buttons{{0x61,7},{0x63,3}}}){
        const auto asks=[&](uint32_t party_size){
            const auto s=state(0x20006,party_size,b,{0x020e2588});
            return s.prompt==Prompt::question && s.box.x==66 && s.box.w==124 && s.assembled==(party_size!=0);
        };
        word(0x021299f0,0);word(window+0x270,0x66);if(!asks(0))return false;
        word(0x021299f0,window);word(window+0x270,0x76);if(!asks(0) || (b[0].first==0x11 && !(asks(1) && asks(2))))return false;
        word(window+0x270,0x70);if(state(0x20006,false,b,{0x020e2588}).page!=Page::slide)return false;
        word(0x021299f0,0);word(window+0x270,0);if(state(0x20006,false,b,{0x020e2588}).page!=Page::slide)return false;
        if(!leader(state(0x20005,false,b)) || !leader(state(0x2000e,false,b)))return false;
    }
    // Yes: the page is left with its button fading out.
    return leader(state(0x2000f,false,{{0x11,3},{0x61,0x107}})) && leader(state(0x2000f,false,{{0x11,3},{0x61,3}}));
}

static bool test_dispatch(){
    Canvas upper(256*192,0xebd38a),lower(256*192,0x799658),out;
    for(int y=26;y<91;++y)for(int x=0;x<4;++x){
        upper[y*256+x]=upper[y*256+255-x]=0xebc369;
    }
    // Dummy markers stand for upper-screen artwork, a capacity digit and
    // two different possible formations. No original game images are used. Lower-screen
    // columns are those of the DS; right of the centre the 16:9 picture has them too.
    upper[120*256+85]=0x990011;
    upper[191*256+160]=0x10baf3;
    lower[45*256+66]=0xa11441;
    lower[53*256+236]=0x793511;
    lower[110*256+113]=0xad54af;
    lower[110*256+142]=0x77aaff;
    lower[179*256+171]=0x712245;
    Layout hits;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false;
    const auto picked=viewer_clan::touch(hits,768,432,2*(113-field_source_x),2*(79+40));
    if(picked.x!=113 || picked.y!=302)return false;
    const auto tab=viewer_clan::touch(hits,384,216,351+13,32+9);
    if(tab.x!=236 || tab.y!=245 || out[41*384+364]!=0x793511)return false;
    const auto empty=viewer_clan::touch(hits,384,216,275,120);
    if(empty.x>=0 || out[50*384+39]!=0xa11441 || out[203*384+299]!=0x712245)return false;
    if(out[(52+129)*384+card_content_x+160-(256-roster_width)]!=0x10baf3 ||
       out[(52+130)*384+card_content_x+160-(256-roster_width)]!=0x102828)return false;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::leader))return false;
    if(out[47*384+66]!=0xa11441 || out[(75+129)*384+card_content_x+160-(256-roster_width)]!=0x10baf3)return false;
    lower[98*256+8]=0x223346;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place)||!hits.pieces.empty())return false;
    lower[98*256+8]=0x799658;
    upper[78*256+130]=0x112233;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false;
    upper[78*256+130]=0xebd38a;
    // A neighbour left of the ring after a swap: 178 columns still fit (spare 11620).
    upper[120*256+70]=upper[120*256+247]=0x112233;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place) ||
       out[(52+29+120-91)*384+card_content_x]!=0x112233 || out[(52+29+120-91)*384+card_content_x+177]!=0x112233 ||
       out[60*384+card_x-1]==0x53372b)return false;
    upper[120*256+70]=upper[120*256+247]=0xebd38a;
    upper[120*256+1]=upper[120*256+254]=0x112233;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::leader))return false;
    upper[120*256+1]=upper[120*256+254]=0xebd38a;
    // Browsing: a portrait in the left gutter (authored mask, no game art) is kept
    // out of the field and drawn whole with the bottom row's offset (+24).
    viewer_jobs_portrait::Portrait face{};
    face.left=0;face.top=90;face.width=40;face.height=102;face.pixels.assign(40*102,1);
    for(int y=90;y<192;++y)for(int x=0;x<40;++x)lower[y*256+x]=0x405060;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false; // the plain edges reject it
    Hidden hidden;hidden.face=&face;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place,hidden))return false;
    if(out[(100+24)*384+5]!=0x405060 || out[(100+9)*384+(35-field_source_x)]==0x405060)return false;
    // A question box: copied whole with the field's offset, its answers tappable.
    Hidden question;question.box={80,90,60,30};
    for(int y=90;y<120;++y)for(int x=80;x<140;++x)lower[y*256+x]=0x223344;
    for(int y=90;y<192;++y)for(int x=0;x<40;++x)lower[y*256+x]=0x799658;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place,question))return false;
    if(out[(100+9)*384+(100-field_source_x)]!=0x223344)return false;
    const auto yes=viewer_clan::touch(hits,384,216,100-field_source_x,100+9);
    if(yes.x!=100 || yes.y!=192+100)return false;
    return true;
}
// The Dispatch pages with units placed, drawn with authored colours: a floor that
// repeats every 32 columns, tiles, a unit, a roster as wide as the DS panel, and
// the windows the game puts over them.
constexpr Rect ds_back{224,173,32,19}; // Back at rest, as wide as the game draws it
struct Scene {
    std::vector<uint8_t> ram=std::vector<uint8_t>(4u*1024u*1024u);
    Canvas upper=Canvas(256*192,0xebd38a),lower,board;
    int strip_text_end = 99; // the last column of the Dispatch strip's words and arrows
    static Canvas& layer(){static Canvas b;return b;}
    static bool& arrived(){static bool b=true;return b;}
    void word(uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)ram[address-0x02000000u+i]=static_cast<uint8_t>(value>>(8*i));
    }
    void node(unsigned i,uint32_t type,uint32_t command){
        const uint32_t address=0x02290000u+0x100*i;
        word(0x02130fc8u+4*i,address);word(address,type);word(address+0x7c,command);word(address+0x78,7);
    }
    static constexpr uint32_t at=0x022b0000; // the open window
    void window(Rect b,uint32_t mode,bool active){
        constexpr uint32_t manager=0x022a0000;
        word(0x021299ec,manager);word(manager,at);word(at,0);word(at+4,0);word(at+0x274,at);word(at+0x270,mode);
        word(at+0x10,uint32_t(b.y)<<16|uint32_t(b.x));word(at+0x14,uint32_t(b.h)<<16|uint32_t(b.w));
        word(at+0x1a8,viewer_prompt::full);
        word(0x021299f0,active?at:0);
    }
    static void fill(Canvas& c,Rect b,uint32_t p){for(int y=b.y;y<b.y+b.h;++y)for(int x=b.x;x<b.x+b.w;++x)c[size_t(y)*256+x]=p;}
    Scene(){
        for(int y=26;y<91;++y)for(int x=0;x<4;++x)upper[y*256+x]=upper[y*256+255-x]=0xebc369;
        // Neighbours at both ends of the panel: 248 columns, 68 more than the older card holds.
        upper[150*256+4]=0x112233;upper[150*256+251]=0x334455;
        upper[191*256+120]=0x10baf3;
        board.resize(256*192);
        for(int y=0;y<192;++y)for(int x=0;x<256;++x)board[y*256+x]=(x%32<16)==(y%32<16)?0x4f8a55:0x5a955f;
        fill(board,{97,110,78,30},0x3060c0);fill(board,{97,118,20,14},0xdb3030);
        fill(board,{110,90,14,24},0x8040a0); // a unit
        layer()=board;arrived()=true;
        word(0x0212ee24,0x000c0002);node(0,0x02135158,0);
        place();
    }
    void set_part_count(uint32_t part_count) {
        set_open_part_count([this](uint32_t address, uint32_t value) { word(address, value); }, part_count);
    }
    void header(){
        fill(lower,{0,0,256,32},0xa55232);
        lower[20*256+40]=0xffffe0;lower[20*256+200]=0xfedcba;
    }
    void place(){
        lower=board;header();
        fill(lower,{34,34,188,29},0xa13219);lower[50*256+150]=0xffff10;
        fill(lower,{225,44,31,20},0xf0b030);lower[50*256+255]=0xf0b033;
        fill(lower,{0,162,96,28},0xf0b031);fill(lower,{161,162,95,28},0xf0b032);lower[170*256+255]=0xf0b034;
        constexpr uint32_t buttons[]={0x11,6,1,2,0x12};
        for(unsigned i=0;i<5;++i)node(i+1,0x020deb14,buttons[i]);
        set_part_count(6);window({},0,false);
    }
    void unit(){                             // picked for placement: portrait, plate and its two buttons
        place();
        node(3,0x020deb14,4);node(2,0x020deb14,5);
        fill(lower,{0,30,20,162},0xc08060);fill(lower,{20,60,71,60},0xc08061); // ears over the banner, a wide hat
        fill(lower,{0,144,122,48},0x204080);
        lower[92*256+130]=0xe0ffff;          // the crystal above the board
    }
    void party(){
        lower=board;header();
        fill(lower,{17,33,228,32},0xa13219);lower[50*256+100]=0x242c1c;lower[50*256+244]=0x1c0c0c;
        fill(lower,{17,72,228,21},0xff8600);fill(lower,{40,76,strip_text_end-39,12},0x402010);
        lower[80*256+241]=0x613011;
        fill(lower,ds_back,0xf0b030);
        node(1,0x020deb14,0x11);node(2,0x020deb14,0x61);set_part_count(3);window({},0,false);
    }
    void question(Rect b){
        party();fill(lower,{b.x+1,b.y-1,b.w-2,b.h},0x963c2c);
        fill(lower,{b.x+10,b.y+8,20,8},0xffffff);
        lower[(b.y+26)*256+b.x+20]=0x123456;lower[(b.y+42)*256+b.x+20]=0xba3456;
        node(3,0x020e2588,0);set_part_count(4);window(b,0x76,true);
    }
    // "Dispatching party. Days remaining: 4" over the party page. One pixel stands for the words of each line.
    void message(Rect box) {
        party();
        fill(lower, {box.x + 1, box.y - 1, box.w - 2, box.h}, 0x963c2c);
        lower[(box.y + 10) * 256 + box.x + 20] = 0x123456;
        lower[(box.y + 26) * 256 + box.x + 20] = 0xba3456;
        node(3, 0x020e2588, 0);
        set_part_count(4);
        window(box, message_shown, false);
    }
};
// The screens as the game delivers them: 0xff in the top byte, which the 3-D layer does not have.
struct Live:View {
    Canvas top,bottom;
    void update(const uint32_t* u,const uint32_t* l,const uint8_t* ram,const viewer_jobs_portrait::Catalog* portraits=nullptr){
        const auto as_shown=[](Canvas& to,const uint32_t* from){
            to.resize(256*192);
            for(size_t i=0;i<to.size();++i)to[i]=from[i]|0xff000000u;
            return to.data();
        };
        View::update(u?as_shown(top,u):u,l?as_shown(bottom,l):l,ram,portraits);
    }
};
static bool same(const View& v,int x,int y,uint32_t p){return (v.canvas[size_t(y)*384+x]&0xffffffu)==p;}
static viewer_layout::Point tap(const View& v,int x,int y){return viewer_clan::touch(v.hits,384,216,x,y);}
static bool from(viewer_layout::Point p,int x,int y){return p.x==x && p.y==192+y;}
static void connect(View& v){
    v.board_source=[](uint32_t* out){
        if(!Scene::arrived())return 0;
        std::copy(Scene::layer().begin(),Scene::layer().end(),out);return 1;
    };
}
// Placement with a roster of 248 columns: the older card refused it, and the page
// fell back to the two DS screens with the first unit placed.
static bool test_placement(){
    Scene s;Live v;connect(v);
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    if(!step() || !v.wants_board || v.hits.pieces.empty())return false;
    // Everything of the roster panel, its frame closed below the page markers.
    if(!same(v,133,127,0x112233) || !same(v,380,127,0x334455) || !same(v,249,168,0x10baf3) || !same(v,249,169,0x102828))return false;
    if(!same(v,129,120,0x4f8a55) && !same(v,129,120,0x5a955f))return false; // floor between board and card
    if(same(v,130,120,0x4f8a55) || same(v,130,120,0x5a955f))return false;
    // The board, the banner, both arrows' roster and every button in its new place.
    if(!same(v,50,130,0xdb3030) || !same(v,127,138,0x3060c0) || !same(v,70,103,0x8040a0))return false;
    if(!same(v,123,50,0xffff10) || !same(v,40,20,0xffffe0) || !same(v,328,20,0xfedcba))return false;
    // The last DS column of Back and of the lower buttons is part of the page.
    if(!same(v,383,44,0xf0b033) || !same(v,383,194,0xf0b034))return false;
    if(!from(tap(v,70,103),117,97) || !from(tap(v,360,45),232,51) || !from(tap(v,30,200),30,176) ||
       !from(tap(v,300,200),172,176) || !from(tap(v,123,50),150,50) || tap(v,250,120).x>=0)return false;
    // A portrait taller than the field and wider than the gutter. The board stays in
    // front, the banner stays whole, and the portrait keeps every pixel between them.
    s.unit();
    if(!step() || v.hits.pieces.empty())return false;
    if(!same(v,10,100,0xc08060) || !same(v,10,54,0xc08060) || !same(v,40,100,0xc08061) || !same(v,40,172,0x204080))return false;
    if(!same(v,50,130,0xdb3030) || !same(v,65,103,0x8040a0) || !same(v,83,98,0xe0ffff))return false;
    if(!same(v,10,45,0xa13219) || !same(v,10,30,0xa55232) || !same(v,123,50,0xffff10))return false;
    // The exit question over the board; nothing else takes a tap.
    s.place();
    constexpr Rect box{51,64,153,56};
    // It is on the screen for seven pictures before it is a dialog that takes input (11262-11268), and
    // grows in place: nothing outside it changes, and it never counts as a portrait over the banner.
    if(!step())return false;
    const auto page=v.canvas;
    for(const int size:{768,2304,3840,4096}){
        s.place();
        const int w=151*size/4096,h=54*size/4096;
        const Rect now{52+(151-w)/2,65+(54-h)/2,w,h};
        Scene::fill(s.lower,now,0x963c2c);s.window(box,0x06,false);
        if(!step() || v.cards!=Cards::placed || v.change.is_running())return false;
        for(int y=0;y<216;++y)for(int x=0;x<384;++x){
            const bool in=now.contains(x+box.x-2,y+box.y-68);
            if(!same(v,x,y,in?0x963c2c:page[size_t(y)*384+x]&0xffffffu))return false;
        }
    }
    s.place();
    Scene::fill(s.lower,box,0x963c2c);s.lower[100*256+80]=0x123456;s.window(box,0x16,true);
    if(!step() || v.hits.pieces.size()!=1 || !same(v,31,104,0x123456) || !from(tap(v,31,104),80,100) || tap(v,300,200).x>=0)return false;
    // The layer without windows is late once: hold, no jump, no touch target.
    s.place();if(!step())return false;
    const auto last=v.canvas;Scene::arrived()=false;
    if(!step() || v.canvas!=last || !v.hits.pieces.empty())return false;
    Scene::arrived()=true;
    if(!step() || v.canvas!=last || v.hits.pieces.empty())return false;
    // A formation the page has no room for goes to both DS screens, untrimmed, soon.
    s.board[120*256+30]=0xdb3030;Scene::layer()=s.board;s.place();
    int held=0;while(step() && held<100)++held;
    return held==View::refused_hold && v.native_pair && v.hits.pieces.empty();
}
// The Spanish question over the placement page is wider than the board. It used to send the page to both DS screens.
static bool test_wide_question_over_placement() {
    constexpr Rect box{20, 64, 216, 56};
    constexpr uint32_t window = 0x963c2c, first_word = 0x123456, last_word = 0x654321, back_foot = 0xf0b033;
    Scene scene;
    Live view;
    connect(view);
    const auto step = [&] {
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        return view.visible && !view.native_pair;
    };
    if (!step() || view.cards != Cards::placed) return false;

    scene.place();
    Scene::fill(scene.lower, box, window);
    scene.lower[80 * 256 + 26] = first_word;
    scene.lower[80 * 256 + 229] = last_word;
    scene.lower[63 * 256 + 230] = back_foot;
    scene.window(box, 0x06, false); // it has opened, but does not take input yet
    if (!step() || view.cards != Cards::placed) return false;
    scene.window(box, 0x16, true);
    constexpr int shift_x = 2 - box.x, shift_y = 68 - box.y;
    return step() && view.cards == Cards::placed && same(view, 26 + shift_x, 80 + shift_y, first_word) &&
           same(view, 229 + shift_x, 80 + shift_y, last_word) && same(view, 230 + 128, 63 - 6, back_foot) &&
           !same(view, 230 + shift_x, 63 + shift_y, back_foot) && // the foot once only, not above the window too
           from(tap(view, 229 + shift_x, 80 + shift_y), 229, 80);
}
// The page without a party and the question over it, in one card from the way in to the answer.
static bool test_overview(){
    Scene s;Live v;connect(v);
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    const auto page=[&](uint32_t at){
        s.lower=s.board;s.header();
        Scene::fill(s.lower,{17,33,228,32},0xa13219);s.lower[50*256+100]=0x242c1c;
        Scene::fill(s.lower,ds_back,0xf0b030);
        s.node(1,0x020deb14,0x11);s.word(0x02290178,3);s.node(2,0x020deb14,0x61);s.set_part_count(3);
        s.word(0x0229007c,at);s.word(0x022900d0,0);s.window({},0,false);
    };
    page(5);
    if(!step() || v.cards!=Cards::overview)return false;
    const auto still=v.canvas;
    if(!same(v,129,126,0x112233) || !same(v,376,126,0x334455) || !same(v,97,50,0x242c1c))return false;
    if(!from(tap(v,97,50),100,50) || !from(tap(v,340,190),232,181) || tap(v,200,190).x>=0)return false;
    for(int i=0;i<200;++i)if(!step() || v.canvas!=still)return false;
    constexpr Rect b{66,68,124,56};
    page(6);
    Scene::fill(s.lower,{b.x+1,b.y-1,b.w-2,b.h},0x963c2c);Scene::fill(s.lower,{b.x+10,b.y+8,20,8},0xffffff);
    s.lower[(b.y+26)*256+b.x+20]=0x123456;s.lower[(b.y+42)*256+b.x+20]=0xba3456;
    s.node(3,0x020e2588,0);s.set_part_count(4);s.window(b,0x76,true);
    for(int i=0;i<200;++i)if(!step())return false;
    if(v.cards!=Cards::party_question || !same(v,252,181,0x123456) || !same(v,252,197,0xba3456) || !same(v,97,50,0x242c1c))return false;
    if(!from(tap(v,252,181),b.x+20,b.y+26) || !from(tap(v,252,197),b.x+20,b.y+42) || v.hits.pieces.size()!=1)return false;
    // The board behind it is the live one, whole: no trace of the window, and no Dispatch strip.
    for(int y=67;y<169;++y)for(int x=10;x<120;++x)
        if(same(v,x,y,0x963c2c) || same(v,x,y,0xffffff) || same(v,x,y,0xff8600))return false;
    // No: the same page again.
    page(5);
    for(int i=0;i<View::dissolve;++i)if(!step())return false;
    return v.canvas==still;
}
// The game slides Back out while the choice of a leader closes, 18 columns a picture. Our own stands still until the next
// page comes, whole, and takes no click any more. In the window it stood 5 columns further right for one picture, cut off.
static bool back_stands_still_on(Cards page) {
    constexpr uint32_t back_colour = 0xf0b030, back_foot = 0xf0b033;
    Scene scene;
    Live view;
    if (page == Cards::overview) {
        connect(view);
    } else { // The older leader page: without the picture of the bare field, and with room for a short roster only.
        scene.upper[150 * 256 + 4] = scene.upper[150 * 256 + 251] = 0xebd38a;
    }
    const auto draw_page = [&](int back_moved_by, bool has_panel) {
        scene.lower = scene.board;
        scene.header();
        if (has_panel) Scene::fill(scene.lower, {17, 33, 228, 32}, 0xa13219);
        for (int y = ds_back.y; y < ds_back.y + ds_back.h; ++y) {
            for (int x = ds_back.x + back_moved_by; x < 256; ++x) {
                scene.lower[size_t(y) * 256 + x] = y == ds_back.y + ds_back.h - 1 ? back_foot : back_colour;
            }
        }
        scene.node(1, 0x020deb14, 0x11);
        scene.word(0x02290178, 3);
        scene.node(2, 0x020deb14, 0x61);
        scene.set_part_count(3);
        scene.word(0x0229007c, 5);
        scene.word(0x022900d0, 0);
        scene.window({}, 0, false);
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        return view.visible && !view.native_pair && view.cards == page;
    };
    const auto back_row = [&] {
        const auto start = view.canvas.begin() + 190 * viewer_clan::width + 325;
        return Canvas(start, start + 55);
    };

    if (!draw_page(5, true) || same(view, 350, 190, back_colour)) return false; // on its way in: not cut off
    for (int i = 0; i < View::dissolve; ++i) {
        if (!draw_page(0, true)) return false;
    }
    if (!same(view, 350, 190, back_colour)) return false;
    if (tap(view, 350, 190).x < 0) return false;
    const Canvas at_rest = back_row();
    for (const int moved_by : {5, 18, 32}) {
        const bool has_panel = moved_by == 5;
        if (!draw_page(moved_by, has_panel) || back_row() != at_rest) return false;
        if (tap(view, 350, 190).x >= 0) return false;
    }
    return true;
}
static bool test_back_stands_still_while_the_game_slides_it_out() { return back_stands_still_on(Cards::overview); }
static bool test_back_stands_still_on_the_older_leader_page() { return back_stands_still_on(Cards::leader); }
// The DS header ends in a dark line at its left. Our header goes further left, so that line does not stand in it.
static bool test_header_without_the_ds_edge() {
    constexpr uint32_t header_edge = 0x283018;
    Scene scene;
    Live view;
    connect(view);
    scene.party();
    for (int y = 0; y < 31; ++y) {
        scene.lower[y * 256 + 4] = header_edge;
    }
    for (int i = 0; i <= View::dissolve; ++i) {
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
    }
    if (!view.visible || view.native_pair || view.cards != Cards::party) {
        return false;
    }
    for (int y = 16; y < 32; ++y) {
        if (same(view, 5 + 4, y, header_edge)) {
            return false;
        }
    }
    return same(view, 5 + 4, 10, header_edge); // on the tab the same place belongs to the tab
}
static bool test_party(){
    Scene s;Live v;connect(v);
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    if(!step())return false;
    const auto placed=v.canvas;
    s.party();
    // Another arrangement: seven mixed pictures without touch targets, then the page.
    int previous=-1;
    for(int i=1;i<View::dissolve;++i){
        if(!step() || !v.hits.pieces.empty())return false;
        const int now=int(v.canvas[180*384+200]>>16);
        if(now<previous)return false;       // green floor to parchment, never back
        previous=now;
    }
    if(!step() || v.hits.pieces.empty() || v.canvas==placed)return false;
    const auto page=v.canvas;
    if(!step() || v.canvas!=page)return false;
    if(!same(v,129,126,0x112233) || !same(v,376,126,0x334455) || !same(v,245,167,0x10baf3) || !same(v,245,168,0x102828))return false;
    if(!same(v,97,50,0x242c1c) || !same(v,40,77,0x402010) || !same(v,119,75,0x613011) || !same(v,27,138,0xdb3030) ||
       !same(v,241,50,0x1c0c0c) || !same(v,122,75,0xff8600))return false; // the strips keep their right edge
    // The shortened strip answers at both ends, the board and Back where they are drawn.
    if(!from(tap(v,40,77),50,82) || !from(tap(v,119,75),241,80) || !from(tap(v,27,138),97,122) ||
       !from(tap(v,340,190),232,181) || tap(v,200,190).x>=0)return false;
    // Both questions: the answers in the bar, the strip and the banner whole behind it.
    for(const Rect b:{Rect{77,68,102,56},Rect{66,68,124,56}}){
        s.question(b);
        for(int i=0;i<View::dissolve;++i)if(!step() || (i+1<View::dissolve && !v.hits.pieces.empty()))return false;
        if(!same(v,252,181,0x123456) || !same(v,252,197,0xba3456) || !same(v,40,77,0x402010) || !same(v,119,75,0x613011))return false;
        if(!same(v,40,190,0xffffff) || !from(tap(v,252,181),b.x+20,b.y+26) || !from(tap(v,252,197),b.x+20,b.y+42))return false;
        if(tap(v,40,77).x>=0 || tap(v,340,190).x>=0 || v.hits.pieces.size()!=1)return false;
        // The window still grows: the last picture, no answers yet.
        s.party();for(int i=0;i<View::dissolve;++i)if(!step())return false;
        if(v.canvas!=page)return false;
        s.question(b);s.lower[(b.y+4)*256+b.x+6]=s.board[0];
        if(!step() || v.canvas!=page || !v.hits.pieces.empty())return false;
        s.party();if(!step() || v.canvas!=page)return false;
    }
    // Three lines of instruction in the two rows of the bar, dimmed page or not.
    s.party();
    for(auto& p:s.lower)p=(p>>1)&0x7f7f7f;
    constexpr Rect tip{7,68,242,56};
    Scene::fill(s.lower,{8,67,241,56},0x963c2c);
    Scene::fill(s.lower,{15,75,220,10},0xf0f0f0);Scene::fill(s.lower,{15,91,224,10},0xf0f0f1);Scene::fill(s.lower,{15,107,38,10},0xf0f0f2);
    s.node(3,0x0213d3dc,0);s.node(4,0x020e2588,0);s.set_part_count(5);s.window(tip,0x106,false);
    for(int i=0;i<View::dissolve;++i)if(!step())return false;
    if(!same(v,24,179,0xf0f0f0) || !same(v,243,179,0xf0f0f0) || !same(v,24,195,0xf0f0f1) || !same(v,247,195,0xf0f0f1) ||
       !same(v,251,195,0xf0f0f2) || !same(v,288,195,0xf0f0f2) || !same(v,40,77,0x402010) || !same(v,27,138,0xdb3030))return false;
    if(!from(tap(v,254,196),18,108))return false;
    // A text that needs three lines in the bar as well is never cut.
    Scene::fill(s.lower,{15,107,120,10},0xf0f0f2);
    v.reset();s.party();for(int i=0;i<2;++i)if(!step())return false;
    Canvas out;Layout hits;bool refused=false;
    Scene::fill(s.lower,{8,67,241,56},0x963c2c);
    Scene::fill(s.lower,{15,75,220,10},0xf0f0f0);
    Scene::fill(s.lower,{15,91,224,10},0xf0f0f1);Scene::fill(s.lower,{15,107,120,10},0xf0f0f2);
    if(draw_party(out,hits,s.upper.data(),s.lower.data(),s.board.data(),v.party,Talk::tip,tip,&refused) || !refused)return false;
    // A second destination under the strip: both DS screens, and never 45 pictures late.
    s.party();Scene::fill(s.lower,{17,100,228,32},0xa13219);
    int held=0;while(step() && held<100)++held;
    if(held!=View::refused_hold || !v.native_pair)return false;
    // A question the bar cannot show is on the DS screens at once.
    v.reset();s.party();if(!step())return false;
    s.question({66,68,124,56});s.upper[5*256+127]=0x252525;
    return !step() && v.native_pair;
}
// The party's leader stands in the destination's panel. He is drawn whole: his clothes can have the colours of the field,
// and he can be taller than the panel. The question over the page keeps the accents on its capital letters.
static bool test_leader_in_panel() {
    constexpr int panel_top = 37, taller_than_panel = 6, page_shift_y = 33 - panel_top, page_shift_x = 6 - 9;
    constexpr uint32_t panel = 0xa13219, clothes = 0xa6beb6, hat = 0xffef00, accent = 0xdfd7cf;
    Scene scene;
    // Half outline (1c0c0c), half field at that place.
    const uint32_t half_outline = ((scene.board[(panel_top + 27) * 256 + 18] >> 1) & 0x7f7f7f) + 0x0e0606;
    Live view;
    connect(view);
    const auto settle = [&] {
        for (int i = 0; i < View::dissolve; ++i) {
            view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        }
        return view.visible && !view.native_pair;
    };
    const auto show_leader = [&] {
        const int field_height = 32 + panel_top - 33;
        for (int y = 32; y < 32 + field_height + 1; ++y) {
            std::copy_n(scene.board.begin() + y * 256, 256, scene.lower.begin() + y * 256);
        }
        Scene::fill(scene.lower, {17, panel_top, 228, 32}, panel);
        scene.lower[panel_top * 256 + 17] = scene.board[panel_top * 256 + 17]; // the panel's round corner
        scene.lower[(panel_top + 27) * 256 + 18] = half_outline;
        Scene::fill(scene.lower, {24, panel_top - taller_than_panel, 6, 8}, hat);
        Scene::fill(scene.lower, {24, panel_top + 2, 12, 20}, clothes);
    };
    // The round corner's soft pixels are mixed with our page, not with the green field.
    const auto corner_is_ours = [&] {
        const uint32_t pixel = view.canvas[size_t(33 + 27) * 384 + 18 + page_shift_x];
        const int red = pixel >> 16 & 255, green = pixel >> 8 & 255;
        return red > green && red > 0x60;
    };
    const auto leader_is_whole = [&] {
        for (int y = panel_top - taller_than_panel; y < panel_top + 2; ++y) {
            if (!same(view, 24 + page_shift_x, y + page_shift_y, hat)) return false;
        }
        for (int y = panel_top + 2; y < panel_top + 22; ++y) {
            if (!same(view, 35 + page_shift_x, y + page_shift_y, clothes)) return false;
        }
        const uint32_t beside_hat = view.canvas[size_t(panel_top - 1 + page_shift_y) * 384 + 40 + page_shift_x] & 0xffffffu;
        const uint32_t corner = view.canvas[size_t(panel_top + page_shift_y) * 384 + 17 + page_shift_x] & 0xffffffu;
        const auto is_field = [](uint32_t pixel) { return pixel == 0x4f8a55 || pixel == 0x5a955f; };
        if (!corner_is_ours()) return false;
        return !is_field(beside_hat) && beside_hat != hat && !is_field(corner) && corner != panel;
    };

    scene.party();
    show_leader();
    if (!settle() || !leader_is_whole()) return false;

    // The window covers a part of the panel. That part comes from the picture before it.
    constexpr Rect box{77, 68, 102, 56};
    scene.question(box);
    show_leader();
    scene.lower[(box.y + 4) * 256 + box.x + 12] = accent;
    if (!settle() || !leader_is_whole()) return false;
    return same(view, 39, 183, accent);
}
// "He cambiado de idea." needs 105 columns, 13 more than the usual place beside Back has.
static bool test_long_answer_is_whole() {
    constexpr Rect box{66, 68, 124, 56};
    constexpr uint32_t first_letter = 0x123456, last_letter = 0xdfd7cf;
    constexpr int answer_row = 42;
    const auto last_letter_at = [&](int needed, int page_x) {
        Scene scene;
        Live view;
        connect(view);
        scene.party();
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        scene.question(box);
        const int answers_x = box.x + 5;
        scene.lower[(box.y + answer_row) * 256 + answers_x] = first_letter;
        scene.lower[(box.y + answer_row) * 256 + answers_x + needed - 1] = last_letter;
        for (int i = 0; i < View::dissolve; ++i) {
            view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        }
        const int page_y = 177 + answer_row - 22;
        return view.visible && !view.native_pair && same(view, page_x, page_y, first_letter) &&
               same(view, page_x + needed - 1, page_y, last_letter) &&
               tap(view, page_x + needed - 1, page_y).x == answers_x + needed - 1;
    };
    return last_letter_at(92, 237) && last_letter_at(105, 220);
}

// Tall ears reach the letters of the quest's name on our page. They stand behind them, but before the paper.
static bool test_ears_behind_heading() {
    constexpr uint32_t rim = 0x3c1c1c, cream = 0xdfd7cf, paper = 0xb26141, ear = 0xe7dfe7;
    Canvas canvas(size_t(viewer_clan::width) * viewer_clan::height, paper);
    const auto pixel = [&](int x, int y) -> uint32_t& { return canvas[size_t(y) * viewer_clan::width + x]; };
    constexpr int panel_top = 38, shift_x = 6 - 9, shift_y = 33 - panel_top;
    pixel(25 + shift_x, 30 + shift_y) = cream;
    pixel(26 + shift_x, 30 + shift_y) = rim;
    const auto page_at = [&](int x, int y) { return x >= 25 && x < 29 && y >= 30 && y < 60 ? ear : 0x6da665u; };
    const auto field_at = [](int, int) { return 0x6da665u; };
    draw_destination(canvas, panel_top, page_at, field_at);
    return pixel(25 + shift_x, 30 + shift_y) == cream && pixel(26 + shift_x, 30 + shift_y) == rim &&
           pixel(27 + shift_x, 30 + shift_y) == ear && pixel(25 + shift_x, 31 + shift_y) == ear;
}

// The message after "Dispatch this party?" was answered with Yes. The page used to go to both DS screens there.
static bool test_message_over_party() {
    constexpr Rect box{82, 76, 92, 40};
    Scene scene;
    Live view;
    connect(view);
    const auto step = [&] {
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        return view.visible && !view.native_pair;
    };
    const auto settle = [&] {
        for (int i = 0; i < View::dissolve; ++i) {
            if (!step()) return false;
        }
        return true;
    };

    scene.party();
    if (!step() || !settle()) return false;
    const Canvas party_page = view.canvas;

    // Memory knows the window before it is on the screen: the page stays as it is, and nothing on it can be tapped.
    scene.window(box, message_shown, false);
    scene.node(3, 0x020e2588, 0);
    scene.set_part_count(4);
    if (!step() || view.canvas != party_page || !view.hits.pieces.empty()) return false;
    if (!view.messages.has(Scene::at)) return false; // or the layer of messages would show it a second time

    // Both lines stand in the bar and the page behind them is whole.
    scene.message(box);
    if (!settle() || view.cards != Cards::party_message) return false;
    const int first_line_x = instruction_bar_x + 20 - instruction_frame;
    const int first_line_y = instruction_bar_y + 10 - instruction_frame;
    if (!same(view, first_line_x, first_line_y, 0x123456)) return false;
    if (!same(view, first_line_x, first_line_y + instruction_line_height, 0xba3456)) return false;
    for (int y = 33; y < 171; ++y) {
        for (int x = 6; x < 378; ++x) {
            if (!same(view, x, y, party_page[size_t(y) * viewer_clan::width + x] & 0xffffffu)) return false;
        }
    }
    // B closes the message in the game, so our Back must reach the game's.
    if (!from(tap(view, 340, 190), 232, 181)) return false;
    // So does a tap anywhere else on the game's screen, and a click in any corner of our page.
    for (const int x : {0, 40, viewer_clan::width - 1}) {
        for (const int y : {0, 77, viewer_clan::height - 1}) {
            if (tap(view, x, y).x < 0) return false;
        }
    }

    // It closes, and the party page stands there until the game leaves it.
    scene.party();
    scene.window(box, message_closed, false);
    scene.node(3, 0x020e2588, 0);
    scene.set_part_count(4);
    if (!step()) return false;
    scene.party();
    return settle() && view.canvas == party_page;
}
// A page of a confirmed party with the strip of one language. The last column of its words and arrows is measured.
struct StripPage {
    static constexpr Rect question_box{66, 68, 124, 56};
    static constexpr Rect message_box{82, 76, 92, 40};
    static constexpr Rect instruction_box{21, 76, 213, 40};
    Scene scene;
    Live view;

    StripPage(dev_game_language::Language language, int strip_text_end) {
        connect(view);
        scene.ram[dev_game_language::language_addr - dev_game_language::main_ram] = static_cast<uint8_t>(language);
        scene.strip_text_end = strip_text_end;
        scene.party();
    }
    // The banner and the strip have not come up from below yet.
    void before_strip() {
        scene.party();
        for (int y = 33; y < 94; ++y) {
            for (int x = 0; x < 256; ++x) scene.lower[y * 256 + x] = scene.board[y * 256 + x];
        }
    }
    void instruction() {
        scene.party();
        for (uint32_t& pixel : scene.lower) pixel = (pixel >> 1) & 0x7f7f7f;
        Scene::fill(scene.lower, {22, 75, 211, 40}, 0x963c2c);
        Scene::fill(scene.lower, {29, 83, 180, 10}, 0xf0f0f0);
        scene.node(3, 0x0213d3dc, 0);
        scene.node(4, 0x020e2588, 0);
        scene.set_part_count(5);
        scene.window(instruction_box, 0x106, false);
    }
    bool step() {
        view.update(scene.upper.data(), scene.lower.data(), scene.ram.data());
        return view.visible && !view.native_pair;
    }
    bool settle() {
        for (int i = 0; i < View::dissolve; ++i) {
            if (!step()) return false;
        }
        return true;
    }
    // The board alone fills the left card: DS rows 66 to 167 from row 67 on, without the card's rounded corners.
    bool board_fills_card() const {
        for (int y = 0; y < 102; ++y) {
            for (int x = 3; x < 113; ++x) {
                if (!same(view, 7 + x, 67 + y, scene.board[size_t(66 + y) * 256 + 77 + x])) return false;
            }
        }
        return true;
    }
    bool strip_stands_in_bottom_row() const {
        for (int y = 0; y < party_strip_h; ++y) {
            for (int x = 0; x < full_strip.w; ++x) {
                const uint32_t on_ds = scene.lower[size_t(full_strip.y + y) * 256 + full_strip.x + x];
                if (!same(view, full_strip_x + x, full_strip_y + y, on_ds)) return false;
            }
        }
        return true;
    }
    uint32_t checksum() const {
        uint32_t sum = 2166136261u;
        for (const uint32_t pixel : view.canvas) sum = (sum ^ (pixel & 0xffffffu)) * 16777619u;
        return sum;
    }
};

// Spanish and French words do not fit into the card: the whole strip stands in the row of Back, and the board has the
// card for itself. It never moves, neither while the strip arrives nor under a question, a message or an instruction.
static bool test_full_strip(dev_game_language::Language language, int strip_text_end) {
    StripPage page(language, strip_text_end);
    page.before_strip();
    if (!page.step() || !page.board_fills_card()) return false;
    if (!same(page.view, 120, 192, 0xff8600)) return false; // the strip's place is kept
    if (tap(page.view, 120, 192).x >= 0) return false;

    page.scene.party();
    if (!page.settle() || page.view.cards != Cards::party_full_strip) return false;
    if (!page.board_fills_card() || !page.strip_stands_in_bottom_row()) return false;
    const Canvas at_rest = page.view.canvas;

    // The strip answers from end to end, Back beside it, and nothing between them.
    if (!from(tap(page.view, 6, 185), 17, 76) || !from(tap(page.view, 233, 185), 244, 76)) return false;
    if (!from(tap(page.view, 340, 190), 232, 181) || tap(page.view, 300, 190).x >= 0) return false;
    // The upper rows of the board lie under the strip on the DS: a click there must not dispatch the party.
    if (tap(page.view, 60, 67).x >= 0 || tap(page.view, 60, 94).x >= 0) return false;
    if (!from(tap(page.view, 60, 95), 130, 94)) return false;

    const auto returns_to_rest = [&] {
        page.scene.party();
        return page.settle() && page.view.canvas == at_rest;
    };
    page.scene.question(StripPage::question_box);
    for (int i = 0; i < View::dissolve; ++i) {
        if (!page.step() || !page.board_fills_card()) return false;
    }
    if (page.view.cards != Cards::party_question || !same(page.view, 252, 181, 0x123456)) return false;
    if (!page.view.messages.has(Scene::at)) return false;
    if (tap(page.view, 60, 190).x >= 0 || !returns_to_rest()) return false;

    page.scene.message(StripPage::message_box);
    for (int i = 0; i < View::dissolve; ++i) {
        if (!page.step() || !page.board_fills_card()) return false;
    }
    if (page.view.cards != Cards::party_message || !returns_to_rest()) return false;

    page.instruction();
    for (int i = 0; i < View::dissolve; ++i) {
        if (!page.step() || !page.board_fills_card()) return false;
    }
    return page.view.cards == Cards::party_tip && same(page.view, 24, 181, 0xf0f0f0) && returns_to_rest();
}
// The destination, the strip's words and Back arrive when our page already stands. Each fades in, none is there from one
// picture to the next, and the board beside them stays live. In the window two of them snapped in (5800 and 5801 of run
// 30c-two-fr).
static bool test_late_parts_fade_in(dev_game_language::Language language, int strip_text_end) {
    struct Spot { int x, y; };
    constexpr Spot in_destination{150, 50}, in_back{350, 190}, on_board{60, 140};
    StripPage page(language, strip_text_end);
    const auto colour_at = [&](Spot spot) { return page.view.canvas[size_t(spot.y) * viewer_clan::width + spot.x] & 0xffffffu; };
    const auto level = [](uint32_t colour, int channel) { return int(colour >> channel & 255); };

    for (const Spot part : {in_destination, in_back}) {
        page.before_strip();
        Scene::fill(page.scene.lower, ds_back, page.scene.board[0]);
        page.view.forget();
        if (!page.settle()) return false;
        const uint32_t empty = colour_at(part), board = colour_at(on_board);
        page.scene.party();
        std::vector<uint32_t> pictures{empty};
        for (int i = 0; i < View::dissolve; ++i) {
            if (!page.step() || colour_at(on_board) != board) return false;
            pictures.push_back(colour_at(part));
        }
        const uint32_t complete = pictures.back();
        if (complete == empty) return false;
        for (size_t i = 1; i < pictures.size(); ++i) {
            for (const int channel : {0, 8, 16}) {
                const int whole_way = std::abs(level(complete, channel) - level(empty, channel));
                const int one_step = std::abs(level(pictures[i], channel) - level(pictures[i - 1], channel));
                if (one_step > whole_way / View::dissolve + 1) return false;
            }
        }
    }
    return true;
}
// When a leader is chosen, or the finished party goes, the game slides the destination down and out. On our page panel and
// words fade out together. In the window the words were gone in one picture, and an empty panel stayed (5156 of 30d-one-en).
static bool test_destination_leaves_as_a_whole() {
    struct Spot { int x, y; };
    constexpr Spot in_panel{150, 50}, on_edge{200, destination_panel.y}, beside_panel{8, 50};
    StripPage page(dev_game_language::Language::english, 104);
    const auto colour_at = [&](Spot spot) { return page.view.canvas[size_t(spot.y) * viewer_clan::width + spot.x] & 0xffffffu; };
    const auto level = [](uint32_t colour, int channel) { return int(colour >> channel & 255); };

    page.scene.party();
    if (!page.settle()) return false;
    std::vector<uint32_t> pictures{colour_at(in_panel)};
    page.before_strip(); // the same screens as on the way in: the destination is below the picture
    for (int i = 0; i < View::dissolve; ++i) {
        if (!page.step()) return false;
        pictures.push_back(colour_at(in_panel));
    }
    const uint32_t paper = colour_at(beside_panel);
    if (pictures.back() != paper || colour_at(on_edge) == destination_outline) return false; // no empty panel
    for (size_t i = 1; i < pictures.size(); ++i) {
        for (const int channel : {0, 8, 16}) {
            const int whole_way = std::abs(level(paper, channel) - level(pictures[0], channel));
            const int one_step = std::abs(level(pictures[i], channel) - level(pictures[i - 1], channel));
            if (one_step > whole_way / View::dissolve + 1) return false;
        }
    }
    return true;
}

// After A the game clears an instruction's words and leaves its window standing empty for about ten pictures. Our bar keeps
// the words for as long, while the board above it lives on, and both go together.
static bool test_instruction_keeps_its_words_until_the_bar_goes() {
    constexpr Rect words_on_ds{29, 83, 180, 10};
    constexpr uint32_t words = 0xf0f0f0, empty_window = 0x963c2c, unit = 0x8040a0;
    constexpr int word_x = 24, word_y = 181;
    StripPage page(dev_game_language::Language::english, 104);
    page.scene.party();
    if (!page.settle()) return false;
    const Canvas at_rest = page.view.canvas;

    page.instruction();
    if (!page.settle() || !same(page.view, word_x, word_y, words)) return false;
    const Canvas with_words = page.view.canvas;
    Scene::fill(page.scene.lower, words_on_ds, empty_window);
    for (int picture = 0; picture < 10; ++picture) {
        if (!page.step() || page.view.canvas != with_words) return false;
    }
    Scene::fill(Scene::layer(), {110, 86, 14, 4}, unit); // the unit stretches
    if (!page.step() || !same(page.view, word_x, word_y, words) || page.view.canvas == with_words) return false;
    Scene::layer() = page.scene.board;

    page.scene.party();
    const auto blue_at_word = [&](const Canvas& canvas) {
        return int(canvas[word_y * viewer_clan::width + word_x] & 255);
    };
    int last_distance = 256;
    for (int picture = 0; picture < View::dissolve; ++picture) {
        if (!page.step()) return false;
        const int distance = std::abs(blue_at_word(page.view.canvas) - blue_at_word(at_rest));
        if (distance >= last_distance) return false;
        last_distance = distance;
    }
    return page.view.canvas == at_rest;
}

// The next words in the same window take the place of the old ones at once, and nothing of those is left beside them.
static bool test_next_instruction_replaces_the_words() {
    constexpr Rect long_line{29, 83, 180, 10}, short_line{29, 83, 90, 10};
    constexpr uint32_t words = 0xf0f0f0, next_words = 0xe0e0e0, empty_window = 0x963c2c;
    StripPage page(dev_game_language::Language::english, 104);
    if (!page.settle()) return false; // the party page, which stays behind the instruction
    page.instruction();
    if (!page.settle() || !same(page.view, 150, 181, words)) return false;
    Scene::fill(page.scene.lower, long_line, empty_window);
    if (!page.step() || !same(page.view, 150, 181, words)) return false;
    Scene::fill(page.scene.lower, short_line, next_words);
    return page.step() && same(page.view, 24, 181, next_words) && !same(page.view, 150, 181, words);
}

// Words of an instruction that has gone never come back in the window of a later one.
static bool test_a_new_instruction_window_has_no_old_words() {
    constexpr uint32_t words = 0xf0f0f0, empty_window = 0x963c2c;
    StripPage page(dev_game_language::Language::english, 104);
    if (!page.settle()) return false;
    page.instruction();
    if (!page.settle() || !same(page.view, 24, 181, words)) return false;
    page.scene.party();
    if (!page.settle()) return false;
    page.instruction();
    Scene::fill(page.scene.lower, {29, 83, 180, 10}, empty_window);
    return page.settle() && !same(page.view, 24, 181, words);
}

static bool test_french_late_parts() { return test_late_parts_fade_in(dev_game_language::Language::french, 190); }
static bool test_english_late_parts() { return test_late_parts_fade_in(dev_game_language::Language::english, 104); }
// A unit walks on the board while the question comes up: outside the bar every picture is the live one, so the unit is
// never seen in two poses. The Spanish page measured in the window (run 41-idea-es) showed two for five pictures.
static bool test_unit_is_never_seen_twice_while_the_bar_changes(dev_game_language::Language language, int strip_text_end) {
    constexpr Rect unit{140, 110, 8, 16};
    StripPage dissolving(language, strip_text_end), live(language, strip_text_end);
    for (StripPage* page : {&dissolving, &live}) {
        page->before_strip();
        if (!page->step()) return false;
        page->scene.party();
        if (!page->settle() || !page->settle()) return false;
    }
    dissolving.scene.question(StripPage::question_box);
    live.scene.question(StripPage::question_box);
    if (!live.settle() || live.view.change.is_running()) return false;

    for (int picture = 1; picture < View::dissolve; ++picture) {
        for (StripPage* page : {&dissolving, &live}) {
            const uint32_t pose = 0xff0000u + static_cast<uint32_t>(picture);
            Scene::fill(page->scene.board, unit, pose);
            Scene::fill(page->scene.lower, unit, pose);
            if (!page->step()) return false;
        }
        if (!dissolving.view.change.is_running()) return false;
        for (int y = 0; y < viewer_clan::height; ++y) {
            for (int x = 0; x < viewer_clan::width; ++x) {
                const bool in_bar = x >= party_bar.x && x < party_bar.x + party_bar.w && y >= party_bar.y;
                const size_t pixel = size_t(y) * viewer_clan::width + x;
                if (!in_bar && dissolving.view.canvas[pixel] != live.view.canvas[pixel]) return false;
            }
        }
    }
    return true;
}

static bool test_spanish_strip() { return test_full_strip(dev_game_language::Language::spanish, 154); }
static bool test_french_strip() { return test_full_strip(dev_game_language::Language::french, 190); }
static bool test_unit_beside_the_spanish_bar() {
    return test_unit_is_never_seen_twice_while_the_bar_changes(dev_game_language::Language::spanish, 154);
}
static bool test_unit_beside_the_english_bar() {
    return test_unit_is_never_seen_twice_while_the_bar_changes(dev_game_language::Language::english, 104);
}

// The owner approved the English page as it is: the short strip above the board. These are the checksums of the whole
// page from before the full strip existed. The first one has no empty panel any more; with the old panel painted onto it,
// it is still the picture of before (0xd792f4f2).
// All five have the four pixels of our own frame under the tab, which the DS header used to cover.
// The last four changed once more when this test's Back got the game's real width; the page itself drew the same.
static bool test_english_strip() {
    StripPage page(dev_game_language::Language::english, 104);
    page.before_strip();
    if (!page.step() || page.checksum() != 0x4b29027au) return false;
    page.scene.party();
    if (!page.settle() || page.view.cards != Cards::party || page.checksum() != 0xae8b2121u) return false;
    page.scene.question(StripPage::question_box);
    if (!page.settle() || page.checksum() != 0x5ac565b7u) return false;
    page.scene.message(StripPage::message_box);
    if (!page.settle() || page.checksum() != 0xce206bd7u) return false;
    page.instruction();
    return page.settle() && page.checksum() == 0x20cebc47u;
}

// Before the destination arrives its place shows the page's own ground, and no panel without words.
static bool test_no_empty_panel_before_the_destination() {
    StripPage page(dev_game_language::Language::french, 190);
    page.before_strip();
    if (!page.settle()) return false;
    const uint32_t ground = page.view.canvas[50 * viewer_clan::width + 8];
    for (int y = destination_panel.y; y < destination_panel.y + destination_panel.h; ++y) {
        for (int x = destination_panel.x; x < destination_panel.x + destination_panel.w; ++x) {
            if (page.view.canvas[size_t(y) * viewer_clan::width + x] != ground) return false;
        }
    }
    return true;
}

// The strip itself decides. If its words are longer than the language lets expect, the page changes over once, softly.
static bool test_strip_decides_against_language() {
    StripPage page(dev_game_language::Language::english, 190);
    page.before_strip();
    if (!page.step() || page.view.cards != Cards::party) return false;
    page.scene.party();
    if (!page.step() || !page.view.change.is_running()) return false;
    return page.settle() && page.view.cards == Cards::party_full_strip && page.board_fills_card() &&
           page.strip_stands_in_bottom_row();
}

// The crystal over a unit on the back tile stands in front of the banner's lower edge.
// It moves with the board as one piece, and the banner behind it stays whole.
// The Back button closes without a gap or a rest of its arrow.
static bool test_back_button(){
    constexpr uint32_t face=0xe7a634,rim=0x652c0c,arrow=0x7d2c14,grass=0x61a24d;
    {
        constexpr int first=BackButton::first;
        const auto at=[&](int x,int y)->uint32_t{
            const int i=x-first,j=y-173,cut=std::max(0,5-std::min(j,18-j));
            if(i<cut || i>=32)return grass;
            if(i==cut || j==0 || j==18)return rim;
            return i>=5 && i<=27 && j==13?arrow:face;
        };
        std::vector<uint32_t> out(384*216,0x963c2c);
        const auto put=[&](int x,int y,uint32_t p){out[size_t(y)*384+x]=p;};
        BackButton::draw(at,put,332,182);
        for(int j=0;j<19;++j){
            const int cut=std::max(0,5-std::min(j,18-j));
            for(int i=0;i<=40;++i){
                const auto p=out[size_t(182+j)*384+332+i];
                const uint32_t want=i<cut || i>40-cut?0x963c2c:i==cut || i==40-cut || j==0 || j==18?rim:
                    i>=5 && i<=27 && j==13?arrow:face;
                if(p!=want)return false;
            }
        }
        Layout hits;BackButton::map(hits,332,182);
        for(int i=0;i<=40;++i){
            const auto p=touch(hits,384,216,332+i,190);
            if(p.x<first || p.x>255 || p.y!=192+181)return false;
        }
    }
    return true;
}
static bool test_crystal(){
    constexpr int dx=placed_field_dx,dy=placed_field_dy;
    constexpr Rect gem{125,56,11,22};
    Scene s;Live v;connect(v);
    Scene::fill(s.board,{120,78,14,24},0x8040a1);Scene::layer()=s.board; // the unit under it
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    const auto whole=[&]{
        int all=0;
        for(const auto p:v.canvas)all+=p==0xe0ffff;
        for(int y=0;y<gem.h;++y)for(int x=0;x<gem.w;++x)if(!same(v,gem.x+dx+x,gem.y+dy+y,0xe0ffff))return false;
        return all==gem.w*gem.h;
    };
    s.place();if(!step())return false;
    const auto bare=v.canvas;
    Scene::fill(s.lower,gem,0xe0ffff);
    if(!step() || !whole())return false;
    for(size_t i=0;i<bare.size();++i)if(v.canvas[i]!=bare[i] && v.canvas[i]!=0xe0ffff)return false;
    // With a portrait whose ears stand over the banner as well.
    s.unit();s.lower[92*256+130]=s.board[92*256+130];Scene::fill(s.lower,gem,0xe0ffff);
    if(!step() || !whole() || !same(v,10,54,0xc08060) || !same(v,10,45,0xa13219) || !same(v,123,50,0xffff10))return false;
    // Equip Units and back: the banner is still known.
    s.word(0x0212ee24,0x00090003);step();if(v.visible)return false;
    s.word(0x0212ee24,0x000c0002);
    if(!step() || !whole())return false;
    // Without any picture of the banner nothing is guessed.
    Live fresh;connect(fresh);
    fresh.update(s.upper.data(),s.lower.data(),s.ram.data());
    return fresh.native_pair || fresh.cards==Cards::placed_small;
}
// While the roster slides, its outermost unit stands on the panel's frame. It used to refuse the page
// for those four pictures (a unit placed, 10654-10657), and the older small card came up instead.
static bool test_sliding_roster(){
    for(int side:{0,252}){ // 27 rows, as measured at 10656
        Scene s;Live v;connect(v);
        const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
        if(!step())return false;                 // the banner is seen before a portrait covers it
        s.unit();if(!step() || v.cards!=Cards::placed)return false;
        const auto still=v.canvas;
        Scene::fill(s.upper,{side,152,4,27},0xcb1010);
        if(!step() || v.cards!=Cards::placed || v.change.is_running())return false;
        for(size_t i=0;i<still.size();++i){
            const int x=int(i%384),y=int(i/384),n=x-placed_card_x-3+well_x;
            const bool unit=n>=side+(side==0) && n<side+3+(side==0) && y>=placed_card_y+3+61 && y<placed_card_y+3+88;
            if(v.canvas[i]!=(unit?0xcb1010:still[i]))return false;
        }
        // The whole frame in other colours is a fading screen, not a unit.
        for(int y=91;y<187;++y)for(int x=0;x<4;++x)s.upper[y*256+x]=0x756134;
        if(whole_well(s.upper.data()))return false;
    }
    return true;
}
// Formations wider than the first one measured, a green unit in front of a portrait,
// and the longest texts of the game.
static bool test_sizes(){
    Scene s;Live v;connect(v);
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    Scene::fill(s.board,{85,110,106,30},0x3060c0);Scene::fill(s.board,{85,118,20,14},0xdb3030);
    Scene::fill(s.board,{88,96,10,20},0x61db20);Scene::layer()=s.board;s.place();
    if(!step() || !same(v,127,120,0x3060c0) || !same(v,23,120,0x3060c0) || !from(tap(v,23,130),85,124))return false;
    const auto still=v.banner.dx;
    if(still!=placed_field_right-190)return false;
    s.unit();if(!step() || !same(v,88+still+2,100+placed_field_dy,0x61db20) || v.banner.dx!=still)return false;
    // Pixels of a text line that arrive on the page, all in one row.
    const auto line=[&](int y,int x,int w,uint32_t ink){for(int i=0;i<w;++i)s.lower[y*256+x+i]=ink;};
    const auto shown=[&](uint32_t ink,int w){
        for(int y=0;y<216;++y){
            int run=0,all=0;
            for(int x=0;x<384;++x){if(same(v,x,y,ink)){++all;++run;if(run==w)return true;}else run=0;}
            if(all)return false;
        }
        return false;
    };
    s.place();line(22,18,119,0xfffee1);line(54,71,114,0xfffee2);       // quest name, destination
    if(!step() || !shown(0xfffee1,119) || !shown(0xfffee2,114))return false;
    s=Scene();for(int x=33;x<108;++x)s.upper[8*256+x]=0xfffee3;         // "Satisfy Petitioner"
    s.party();line(22,18,119,0xfffee1);line(40,49,174,0xfffee2);line(54,60,107,0xfffee4);
    v.reset();
    if(!step() || !shown(0xfffee1,119) || !shown(0xfffee2,174) || !shown(0xfffee3,75) || !shown(0xfffee4,107))return false;
    // The leader page before a party is chosen.
    s.lower=s.board;Scene::fill(s.board,{97,110,78,30},0x4f8a55);
    for(int y=0;y<192;++y)for(int x=0;x<256;++x)s.board[y*256+x]=(x%32<16)==(y%32<16)?0x4f8a55:0x5a955f;
    Scene::fill(s.board,{122,110,20,14},0xdb3030);Scene::layer()=s.board;
    for(int x=0;x<4;++x)s.upper[150*256+4]=s.upper[150*256+251]=0xebd38a;
    s.lower=s.board;s.header();Scene::fill(s.lower,{17,33,228,32},0xa13219);
    line(22,18,119,0xfffee1);line(40,49,174,0xfffee2);line(54,60,107,0xfffee4);
    s.node(1,0x020deb14,0x63);s.set_part_count(2);
    v.reset();
    if(!step() || v.cards!=Cards::overview || !shown(0xfffee1,119) || !shown(0xfffee2,174) || !shown(0xfffee3,75) || !shown(0xfffee4,107))return false;
    // The roster with units on both sides of the first one, 252 columns wide (Dec 22, seven of eight units): whole, on the
    // same card, for as long as the page stands. The enlarged board had 180 columns for it and gave up after 45 pictures.
    for(int x:{4,60,128,200,251})Scene::fill(s.upper,{x,150,1,20},0xfffee5);
    for(int i=0;i<200;++i)if(!step() || v.cards!=Cards::overview)return false;
    int columns=0;
    for(int x=0;x<384;++x)columns+=same(v,x,140,0xfffee5) || same(v,x,130,0xfffee5);
    if(columns!=5)return false;
    // A second destination has no place on this page.
    Scene::fill(s.lower,{17,72,228,31},0xa13220);
    int pictures=0;while(step() && ++pictures<200){}
    return pictures<=View::board_hold && v.native_pair;
}
// Two, three or four destinations: more strips than these pages have a place for.
// Both DS screens show them, on every page, soon, and for good.
static bool test_destinations(){
    for(int count=2;count<=4;++count)for(int page=0;page<3;++page)for(int before=0;before<2;++before){
        Scene s;Live v;connect(v);
        const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
        const auto put=[&]{
            if(page==0)s.place();
            else s.party();
            if(page==2){s.node(1,0x020deb14,0x63);s.set_part_count(2);}
        };
        put();if(before && !step() && page!=2)return false;
        for(int k=1;k<count;++k)Scene::fill(s.lower,{17,33+33*k,228,31},0xa13219+unsigned(k));
        int late=0;while(step() && late<200)++late;
        if(late>(page==2?View::board_hold:View::refused_hold)+View::dissolve)return false;
        for(int i=0;i<20;++i)if(step() || !v.native_pair || !v.hits.pieces.empty())return false;
        // The extra picture of the board is no longer asked for, until the page changes.
        if(page!=2 && v.wants_board)return false;
        s.party();s.node(1,0x020deb14,0x63);s.set_part_count(2);step();
        if(!v.wants_board)return false;
    }
    return true;
}
// Back from Equip Units the page fades in with its controller already there. The bare
// field comes first and turns into the page; the two DS screens never flash up.
static bool test_fade_in(){
    Scene s;Live v;connect(v);
    s.place();
    const auto page=s.lower;
    auto lit=page;                          // its controls come with the last picture
    for(int y=160;y<192;++y)for(int x=0;x<256;++x)lit[y*256+x]=s.board[y*256+x];
    for(int light=2;light<=16;light+=2){
        if(light==16)lit=page;
        for(size_t i=0;i<lit.size();++i){
            uint32_t color=0;
            for(int b:{0,8,16})color|=((lit[i]>>b&255)*unsigned(light)/16)<<b;
            s.lower[i]=color;
        }
        v.update(s.upper.data(),s.lower.data(),s.ram.data());
        if(!v.visible || v.native_pair || (light<16 && !v.hits.pieces.empty()))return false;
    }
    int previous=-1;
    for(int i=0;i<View::dissolve;++i){       // roster paper appears over the field, never back
        const int now=int(v.canvas[120*384+260]>>16);
        if(now<previous || v.native_pair)return false;
        previous=now;v.update(s.upper.data(),s.lower.data(),s.ram.data());
    }
    if(v.hits.pieces.empty() || v.cards!=Cards::placed)return false;
    // With its controls up it is a page, not an entry: what cannot be drawn keeps both DS
    // screens at once, never the bare field with those controls repeated at both sides
    // (first Dispatch route, frames 10934-10962 and 11042-11050).
    v.reset();for(auto& p:s.lower)p=(p>>1)&0x7f7f7f;
    v.update(s.upper.data(),s.lower.data(),s.ram.data());
    if(v.visible || !v.native_pair || v.entering)return false;
    // A page that never becomes readable is not covered for ever.
    v.reset();for(int y=160;y<192;++y)for(int x=0;x<256;++x)s.lower[y*256+x]=(s.board[y*256+x]>>1)&0x7f7f7f;
    int bare=0;while(v.update(s.upper.data(),s.lower.data(),s.ram.data()),v.visible && bare<200)++bare;
    if(!bare || bare>View::max_hold)return false;
    for(int i=0;i<60;++i){v.update(s.upper.data(),s.lower.data(),s.ram.data());if(!v.native_pair)return false;}
    return true;
}
// Quick presses: the page changes again before the pictures of the last change are
// through, or the scene ends there. Whatever came before, the page that stays is the
// one a fresh view draws, with its touch targets.
static bool test_quick_changes(){
    constexpr Rect ask{77,68,102,56},call{66,68,124,56};
    const auto show=[&](Scene& s,int page){
        s.word(0x0212ee24,page==4?0x00090003:0x000c0002);
        if(page==0)s.place();
        else if(page==1)s.party();
        else if(page==2)s.question(ask);
        else if(page==3)s.question(call);
    };
    Scene s;
    const auto step=[&](Live& v){v.update(s.upper.data(),s.lower.data(),s.ram.data());};
    Canvas want[4];
    for(int page=0;page<4;++page){
        Live fresh;connect(fresh);
        if(page>1){show(s,1);for(int i=0;i<View::dissolve;++i)step(fresh);}
        show(s,page);for(int i=0;i<=View::dissolve;++i)step(fresh);
        if(!fresh.visible || fresh.hits.pieces.empty())return false;
        want[page]=fresh.canvas;
    }
    Live v;connect(v);
    uint32_t seed=1;
    const auto random=[&](int n){seed=seed*1664525u+1013904223u;return int((seed>>16)%unsigned(n));};
    for(int round=0;round<400;++round){
        int page=0;
        for(int k=random(6);k>=0;--k){
            page=page==1?random(5):random(2);  // a question only opens on the party page
            show(s,page);
            for(int i=random(10);i>=0;--i){
                Scene::arrived()=random(8)!=0;step(v);
                if(page==4?v.visible || v.native_pair || v.wants_board:v.visible && v.change.is_running() && !v.hits.pieces.empty())return false;
            }
        }
        Scene::arrived()=true;
        if(page==4)continue;
        // The strip behind a question comes from the party page. When that was never
        // drawn, both DS screens take over at once.
        if(page>1 && !v.party.ready()){step(v);if(!v.native_pair)return false;continue;}
        for(int i=0;i<=View::dissolve;++i)step(v);
        if(!v.visible || v.canvas!=want[page] || v.hits.pieces.empty())return false;
    }
    return true;
}
// The older card still serves a formation too wide for the new page.
static bool test_hold(){
    Scene s;Live v;connect(v);
    s.upper[150*256+4]=s.upper[150*256+251]=0xebd38a;
    Scene::fill(s.board,{40,120,20,10},0x3060c0);Scene::layer()=s.board;s.place();
    const auto step=[&]{v.update(s.upper.data(),s.lower.data(),s.ram.data());return v.visible && !v.native_pair;};
    if(!step() || v.cards!=Cards::placed_small || v.hits.pieces.empty())return false;
    const auto saved=v.canvas;
    // A slide it cannot draw keeps it, without touch targets, for a short time only.
    s.lower[100*256+5]=0x223346;
    for(int i=0;i<View::refused_hold;++i)if(!step() || v.canvas!=saved || !v.hits.pieces.empty())return false;
    if(step())return false;
    s.lower[100*256+5]=s.board[100*256+5];
    if(!step())return false;
    // The tutorial's two controls while the destination slides away.
    s.set_part_count(3);s.node(1,0x020deb14,0x63);s.node(2,0x020deb14,0x61);
    for(int n=0;n<37;++n)if(!step() || v.canvas!=saved || !v.hits.pieces.empty() || !v.wants_board)return false;
    s.node(1,0x020deb14,0x62); // unrelated, must never be held
    if(step())return false;
    s.node(1,0x020deb14,0x63);v.reset();
    return !step() && v.native_pair;
}
static bool test_board(){
    Canvas upper(256*192,0xebd38a),lower(256*192,0x799658),board=lower,out;
    for(int y=26;y<91;++y)for(int x=0;x<4;++x)
        upper[y*256+x]=upper[y*256+255-x]=0xebc369;
    board[104*256+128]=0xdb3030;
    for(int x=17;x<245;++x)lower[40*256+x]=0xa13219;
    lower[71*256+234]=0x671008;
        Layout hits;
    constexpr Rect tip{8,76,240,40};
    if(window_filled(lower.data(),tip) || window_filled(lower.data(),{}))return false;
    for(int x:{14,241})for(int y:{80,111})lower[y*256+x]=0x963c2c;
    if(!window_filled(lower.data(),tip))return false;
    lower[111*256+241]=0x799658;
    if(window_filled(lower.data(),tip))return false;
    lower[50*256+100]=0x242c1c; // the dark outline of "Lv." is greenish, but not floor
    if(!draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::leader))return false;
    if(out[43*384+97]!=0x242c1c)return false;
    if(out[64*384+231]!=0x671008 || viewer_clan::touch(hits,384,216,231,64).y!=192+71)return false;
    for(int x=83;x<85;++x)for(int y=107;y<109;++y){
        auto p=viewer_clan::touch(hits,1152,648,3*x+2,3*y+2);
        if(p.x!=128 || p.y!=192+104 || out[y*384+x]!=0xdb3030)return false;
    }
    if(viewer_clan::touch(hits,384,216,6,107).x!=-1)return false;
    if(!draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::placement_tip,false,nullptr,tip))return false;
    if(viewer_clan::touch(hits,384,216,349,190).x!=-1)return false;
    if(!draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::leader_tip,false,nullptr,tip))return false;
    const auto message=viewer_clan::touch(hits,384,216,49,190);
    if(message.x!=41 || message.y!=192+94)return false;
    if(draw_board(out,hits,upper.data(),lower.data(),nullptr,Prompt::leader_tip,false,nullptr,tip) || !hits.pieces.empty())return false;
    board[128*256+186]=0x542410; // adjacent slot outside zoom
    if(draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::leader))return false;
    board[128*256+186]=0x799658;
    upper[5*256+127]=0x252525; // wide objective
    bool refused=false;
    if(draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::leader,false,&refused) || !refused)return false;
    // A roster too wide for this card is a refusal, not a part still on its way.
    upper[5*256+127]=0xebd38a;
    upper[120*256+1]=upper[120*256+254]=0x112233;
    refused=false;
    return !draw_board(out,hits,upper.data(),lower.data(),board.data(),Prompt::leader,false,&refused) && refused;
}
// A quest or formation the board cannot show. The leader page must stay up with
// its touch targets, and a live question must not hide behind the held card.
static bool test_refused(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)ram[address-0x02000000u+i]=static_cast<uint8_t>(value>>(8*i));
    };
    const auto node=[&](unsigned i,uint32_t type,uint32_t command){
        const uint32_t address=0x02290000u+0x100*i;
        word(0x02130fc8u+4*i,address);word(address,type);word(address+0x7c,command);word(address+0x78,7);
    };
    Canvas upper(256*192,0xebd38a),lower(256*192,0x799658);
    for(int y=26;y<91;++y)for(int x=0;x<4;++x)
        upper[y*256+x]=upper[y*256+255-x]=0xebc369;
    lower[104*256+128]=0xdb3030;
    for(int x=17;x<245;++x)lower[40*256+x]=0xa13219;
    const auto leader=[&]{set_open_part_count(word,2);node(1,0x020deb14,0x63);};
    word(0x0212ee24,0x000c0002);node(0,0x02135158,0);leader();
    Live v;
    const auto step=[&]{v.update(upper.data(),lower.data(),ram.data());};
    const auto steady=[&]{step();return v.visible && !v.native_pair && (v.change.is_running() || !v.hits.pieces.empty());};
    if(!steady() || v.plain)return false; // the board fits
    const auto large=v.canvas;
    // The heading stops fitting while the page is up: one hold, then the older layout.
    upper[5*256+127]=0x252525;
    for(int i=0;i<View::board_hold;++i){step();if(!v.visible || v.native_pair || v.canvas!=large)return false;}
    for(int i=0;i<200;++i)if(!steady() || v.canvas==large)return false;
    // Settled: a picture that fits again does not swap the layout back.
    upper[5*256+127]=0xebd38a;
    if(!steady() || v.canvas==large)return false;
    // Opening the page on such a quest never holds or drops a picture.
    v.reset();upper[5*256+127]=0x252525;
    for(int i=0;i<200;++i)if(!steady())return false;
    // One late picture on entry still moves on to the board.
    v.reset();if(!steady())return false;
    upper[5*256+127]=0xebd38a;
    for(int i=0;i<View::dissolve;++i)if(!steady())return false;
    if(v.canvas!=large)return false;

    // A held picture keeps the light level its exit fade needs.
    word(0x021299f0,0);v.reset();v.fade.full=1234;v.shown=true;
    node(1,0x020deb14,0x63);node(2,0x020deb14,0x61);set_open_part_count(word,3);
    step();
    return v.visible && v.held==1 && v.fade.full==1234;
}
// The old overview is visible but is never a target while the first instructions open.
static bool check_held_overview(const uint8_t* ram) {
    Canvas blank(256 * 192);
    const Canvas picture(dispatch_resume::pixels, 0x413c53);
    constexpr uint64_t frame = 120;
    View previous;
    previous.target = previous.canvas = picture;
    previous.cards = Cards::overview;
    previous.shown = true;
    previous.held = 1;
    previous.update(blank.data(), blank.data(), ram, nullptr, frame);
    if (!previous.visible || previous.held != 2 || !previous.hits.pieces.empty()) return false;
    Canvas data;
    auto& saved = dispatch_resume::overview;
    saved.append(data, frame);
    if (data.empty()) return false;
    for (uint64_t delay : {0u, 1u}) {
        if (saved.read(data.data(), data.size() * sizeof(uint32_t), 0, frame) != 0) return false;
        View loaded;
        loaded.update(blank.data(), blank.data(), ram, nullptr, frame + delay);
        if (!loaded.visible || loaded.native_pair || loaded.canvas != picture ||
            !loaded.hits.pieces.empty() || loaded.held != 2 + static_cast<int>(delay)) {
            return false;
        }
    }
    saved = {};
    return true;
}

// The party page under a question comes back with a saved state.
static bool test_covered_page_of_a_saved_state() {
    constexpr uint64_t frame = 120;
    const Canvas page(Uncovered::screen, 0x413c53), field(Uncovered::screen, 0x69a671);
    for (const bool assembled : {true, false}) {
        View saved;
        Uncovered& covered = assembled ? saved.party : saved.bare;
        covered.remember_page(page.data(), field.data());
        covered.strip = StripPlace::bottom_row;
        covered.strip_is_decided = assembled;
        saved.visible = true;
        saved.cards = Cards::overview;
        saved.remember_covered_page(frame); // no party yet, so no question or message
        Canvas data;
        page_resume::record.append(data, frame);
        if (!data.empty()) return false;
        saved.cards = assembled ? Cards::party : Cards::party_question; // the message can open right after the load
        saved.remember_covered_page(frame);
        page_resume::record.append(data, frame);
        if (page_resume::record.read(data.data(), data.size() * sizeof(uint32_t), frame) != 0) return false;
        View loaded;
        loaded.restore_covered_page(frame + 1);
        const Uncovered& result = assembled ? loaded.party : loaded.bare;
        const Uncovered& other = assembled ? loaded.bare : loaded.party;
        if (result.lower != page || result.field != field || result.strip != StripPlace::bottom_row ||
            result.strip_is_decided != assembled || result.back.is_known() || other.ready()) {
            return false;
        }
    }
    return true;
}

// Dispatch opened a second time. The buttons of the first visit are still in the game's list, in places far behind:
// the leader's Back (0x63) hidden, the party page's Back (0x61) shown in its stead.
static bool test_later_visit() {
    constexpr uint32_t formation = 0x02290000, leader_back = 0x02291000, party_back = 0x02292000;
    constexpr uint32_t hidden = 3, shown = 7;
    std::vector<uint8_t> ram(4u * 1024u * 1024u);
    const auto word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - 0x02000000u, &value, 4);
    };
    const auto put_part = [&](uint32_t place, uint32_t object, uint32_t kind, uint32_t state, uint32_t number) {
        word(viewer_parts::list + 4 * place, object);
        word(object, kind);
        word(object + 0x78, state);
        word(object + 0x7c, number);
    };
    put_part(8, leader_back, 0x020deb14, hidden, 0x63);
    put_part(11, party_back, 0x020deb14, hidden, 0x61);

    // The field fades in: its first part alone, and the hidden buttons do not make it another page.
    word(0x0212ee24, 0x00090002);
    put_part(0, 0x02293000, 0x020def9c, shown, 0);
    word(viewer_parts::list_count, 3);
    if (boundary({ram.data()}, false) != Boundary::enter) return false;
    word(leader_back + 0x78, shown);
    if (boundary({ram.data()}, false) != Boundary::none) return false;
    word(leader_back + 0x78, hidden);

    // The page without a party: coming in before its instructions (0x10c), and at rest (0x105).
    word(0x0212ee24, 0x000c0002);
    word(party_back + 0x78, shown);
    for (uint32_t step : {0x0800010cu, 0x08000105u}) {
        put_part(3, formation, 0x02135158, shown, step);
        if (read_state({ram.data()}).page != Page::leader) return false;
    }

    // Its instructions, step 0x10d: a notice with a text box of 240 x 40.
    constexpr uint32_t manager = 0x022a0000, window = 0x022b0000;
    word(0x021299ec, manager);
    word(manager, window);
    word(window + 0x274, window);
    word(window + 0x270, 0x106);
    word(window + 0x10, 0x004c0008);
    word(window + 0x14, 0x002800f0);
    put_part(3, formation, 0x02135158, shown, 0x0800010d);
    put_part(7, 0x02294000, 0x0213d3dc, shown, 0);
    put_part(9, 0x02295000, 0x020e2588, shown, 0);
    return read_state({ram.data()}).prompt == Prompt::leader_tip && check_held_overview(ram.data());
}
static bool test_boundary(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)ram[address-0x02000000u+i]=static_cast<uint8_t>(value>>(8*i));
    };
    word(0x0212ee24,0x90002);set_open_part_count(word,1);
    word(0x02130fc8,0x02290000);word(0x02290000,0x020def9c);
    Live v;
    Canvas l(256*192,0x408048),u(256*192,0);
    v.update(u.data(),l.data(),ram.data());
    if(v.visible || v.native_pair)return false; // no tile
    for(int y=118;y<128;++y)for(int x=108;x<119;++x)l[y*256+x]=0xf82010;
    for(int x=0;x<256;++x)l[x]=0x903030;
    l[47]=0xffffe0;l[215]=0xfedcba;
    v.update(u.data(),l.data(),ram.data());
    if(!v.visible || v.shown || !v.hits.pieces.empty() || v.canvas[47]!=0xffffe0 ||
       v.canvas[343]!=0xfedcba || v.canvas[121*384+174]!=0xf82010 ||
       v.canvas[121*384]!=0x408048 || v.canvas.back()!=0x408048)return false;
    {   // The game's own buttons over the field: a page of its own, never the entry picture.
        Canvas b=l;for(int y=160;y<192;++y)for(int x=0;x<96;++x)b[y*256+x]=0xf0b031;
        if(!field_entering(l.data()) || field_entering(b.data()))return false;
        // A diamond floor whose right half came one column early (the old 16:9 picture) misses its edges.
        Canvas d=l;for(int y=32;y<192;++y)for(int x=0;x<256;++x)if(x<108 || x>=119 || y<118 || y>=128)
            d[y*256+x]=x%32<16?0x408048:0x509050;
        if(!field_entering(d.data()))return false;
        entering_picture(v.canvas,d.data());
        // The last DS column belongs to the picture: no filled column between it and the repeat.
        for(int y=40;y<190;y+=30)if(v.canvas[size_t(y)*384+319]!=d[size_t(y)*256+255] || v.canvas[size_t(y)*384+320]!=d[size_t(y)*256])return false;
    }
    // The field also fades in before the scene has its number, from the first picture with colours on.
    word(0x0212ee24,0x90000);
    for(unsigned k:{2u,8u,15u,16u}){
        Canvas dim=l;
        for(auto& p:dim){uint32_t c=0;for(int s:{0,8,16})c|=((p>>s&255)*k/16&0xfcu)<<s;p=c;}
        v.reset();v.update(u.data(),dim.data(),ram.data());
        if(!v.visible || v.native_pair || v.entering!=1 || v.canvas[121*384]!=dim[121*256])return false;
    }
    set_open_part_count(word,2);word(0x02130fcc,0x02290100);word(0x02290100,0x020e40bc);
    v.update(u.data(),l.data(),ram.data());if(v.visible)return false; // another scene that starts with this widget
    set_open_part_count(word,1);word(0x0212ee24,0x90002);
    word(0x021299f0,0x022b0000);
    v.update(u.data(),l.data(),ram.data());if(v.visible)return false;
    word(0x021299f0,0);set_open_part_count(word,4);
    for(unsigned i=1;i<=3;++i){
        const auto node=0x02290000+0x100*i;
        word(0x02130fc8+4*i,node);word(node,i==3?0x02135158:0x020e40bc);
    }
    for(unsigned scene:{2u,0x90002u}){
        word(0x0212ee24,scene);
        v.reset();v.shown=true;v.canvas.assign(384*216,0xffffff);
        l.assign(256*192,0x408048);v.fade.full=field_light(l.data());
        for(unsigned k:{16u,12u,8u,2u,1u}){
            l.assign(256*192,k*8u<<8);
            v.update(u.data(),l.data(),ram.data());
            if(!v.visible || !v.hits.pieces.empty() || v.fade.previous!=int(k) ||
               (k==8 && v.canvas[0]!=0x828282))return false;
        }
        l.assign(256*192,0);
        v.update(u.data(),l.data(),ram.data());
        if(v.visible || v.shown || v.native_pair)return false;
    }
    word(0x02290300,0x020e40bc);
    return boundary({ram.data()},true)==Boundary::none;
}
int main(){
    constexpr struct {const char* name;bool (*run)();} tests[]={
        {"owner",test_owner},{"leftovers",test_leftovers},{"dispatch",test_dispatch},{"placement",test_placement},{"overview",test_overview},{"back stands still",test_back_stands_still_while_the_game_slides_it_out},
        {"back stands still, older leader page",test_back_stands_still_on_the_older_leader_page},{"party",test_party},{"header edge",test_header_without_the_ds_edge},{"leader in the panel",test_leader_in_panel},{"message over the party page",test_message_over_party},
        {"English strip",test_english_strip},{"French late parts",test_french_late_parts},{"English late parts",test_english_late_parts},
        {"destination leaves",test_destination_leaves_as_a_whole},
        {"instruction keeps its words",test_instruction_keeps_its_words_until_the_bar_goes},
        {"next instruction",test_next_instruction_replaces_the_words},
        {"new instruction window",test_a_new_instruction_window_has_no_old_words},
        {"no empty panel",test_no_empty_panel_before_the_destination},
        {"wide question",test_wide_question_over_placement},
        {"long answer",test_long_answer_is_whole},{"ears behind heading",test_ears_behind_heading},{"Spanish strip",test_spanish_strip},{"French strip",test_french_strip},
        {"unit beside the Spanish bar",test_unit_beside_the_spanish_bar},
        {"unit beside the English bar",test_unit_beside_the_english_bar},
        {"strip against language",test_strip_decides_against_language},
        {"quick changes",test_quick_changes},{"back button",test_back_button},{"crystal",test_crystal},{"sliding roster",test_sliding_roster},{"sizes",test_sizes},
        {"destinations",test_destinations},{"fade in",test_fade_in},{"hold",test_hold},
        {"board",test_board},{"refused",test_refused},{"boundary",test_boundary},
        {"later visit",test_later_visit},
        {"covered page of a saved state",test_covered_page_of_a_saved_state}};
    for(const auto& t:tests)if(!t.run()){std::printf("dev_window_dispatch: %s FAIL\n",t.name);return 1;}
    std::puts("dev_window_dispatch: PASS");
    return 0;
}
