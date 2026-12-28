// The Bazaar's "A new item is available for purchase" page (dev_bazaar_new_item.hpp).
// Authored memory, font and screens only (places, sizes and ways as measured; no game data, no captures).
#include "dev_bazaar_new_item.hpp"
#include "open_parts_fixture.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"new item check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_new_item;

namespace {
constexpr uint32_t record=0x02139b70,panel=0x02200000,pill=0x02200200,root=0x02200400,manager=0x02310000,node=0x02300400;
constexpr uint32_t room=0x506070,brown=0x7d3424,letter=0xdfd7cf;
struct Page {
    std::vector<uint8_t> ram=std::vector<uint8_t>(viewer_shop::ram_size,0);
    std::vector<uint32_t> upper=std::vector<uint32_t>(256*192,0xffffff),lower=std::vector<uint32_t>(256*192,room);
    State state;viewer_fitting_room::Tracker names;viewer_law::Assets assets;
    void w8(uint32_t a,int v){ram[a-viewer_shop::ram_base]=static_cast<uint8_t>(v);}
    void w16(uint32_t a,int v){w8(a,v&255);w8(a+1,v>>8);}
    void w32(uint32_t a,uint32_t v){w16(a,int(v&0xffff));w16(a+2,int(v>>16));}
    // Entry 1 and entry `at` have a text of their own, every other one is one letter.
    void group(uint32_t a,int count,const std::string& one,int at=0,const std::string& text={}){
        w16(a,count);
        uint32_t off=2u+10u*static_cast<uint32_t>(count);
        for(int i=0;i<count;++i){
            const std::string s=i==1?one:at && i==at?text:std::string(1,'\2');
            w32(a+2+10u*static_cast<uint32_t>(i),uint32_t(s.size()+1));w32(a+6+10u*static_cast<uint32_t>(i),off);
            for(char c:s)w8(a+off++,static_cast<uint8_t>(c));
            w8(a+off++,0);
        }
    }
    Page(){
        assets.font.chars={0x2603};assets.font.width={1};assets.font.image.assign(16,0);
        w32(viewer_page_memory::scene_addr,0x90002);
        w32(record,0x03000201);w32(record+4,0x020a0002);
        for(uint32_t i=0;i<3;++i)w32(record+8+4*i,0xffffffff);
        w32(viewer_shop::selected_item_addr,3);
        w16(viewer_shop::item_table_addr+3*viewer_shop::item_size,1);
        w8(viewer_shop::item_table_addr+3*viewer_shop::item_size+uint32_t(viewer_shop::stat_offset[viewer_shop::attack]),34);
        const char list[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
        std::memcpy(&ram[0x331000],list,sizeof(list));
        // The descriptions are told from the names by their length. This one has two lines and a blank one between them.
        group(0x02348000,viewer_shop::item_name_count,std::string(60,'\3'),3,"\2\3\xC0\1\xC0\1\2\2\xC2\1\2");
        group(0x02338000,viewer_shop::item_name_count,"\3",3,"\3\4\5");
        group(0x02350000,viewer_shop::ability_name_count,"\3");group(0x02358000,viewer_shop::job_name_count,"\3");
        w32(0x021299ec,manager);
        widgets(false,false);
    }
    void widgets(bool words,bool button){
        const uint32_t base=viewer_parts::list;
        w32(base,root);w32(root,0x020def9c);w32(root+0x78,7);
        w32(base+4,words?panel:0);w32(panel,0x021078a0);
        w32(base+8,button?pill:0);w32(pill,0x020deb14);w32(pill+0x7c,0x49);
        set_open_part_count([this](uint32_t a,uint32_t v){w32(a,v);},3);
    }
    void way(uint32_t object,int value,uint32_t flags){w32(object+0x60,uint32_t(value));w32(object+0x78,flags);}
    void window(int size){
        w32(manager,size<0?0:node);w32(node,0);w32(node+4,0);w32(node+0x274,node);
        w32(node+0x10,44u<<16|41u);w32(node+0x14,40u<<16|173u);w32(node+0x1a8,uint32_t(std::max(size,0)));
    }
    void fill(int x,int y,int w,int h,uint32_t v){for(int j=std::max(0,y);j<std::min(192,y+h);++j)for(int i=std::max(0,x);i<std::min(256,x+w);++i)lower[size_t(j*256+i)]=v;}
    // The game's lower screen: the description's panel `low` rows below its place, the button `away` columns off.
    void screen(int low,int away,bool message){
        std::fill(lower.begin(),lower.end(),room);
        if(message){fill(41,44,173,40,0x963c2c);fill(60,53,20,5,letter);fill(48,70,14,5,0x4080c0);}
        if(low<96)fill(0,116+low,256,76,brown);
        for(int k=0;k<3;++k)fill(8,122+15*k+low,60,8,letter);
        if(away<128){fill(-away,177,93,15,0xe7a634);fill(93-away,182,1,3,0xffcf55);fill(94-away,182,1,3,0);fill(5-away,180,8,6,0xffffef);}
    }
    void item_page(){for(auto& p:upper)p=0x202020;
        upper[4*256+60]=0x0082a2;upper[4*256+200]=0x00598a;upper[68*256+20]=0x00ebdb;upper[70*256+44]=0x3028aa;}
    static uint32_t shade(uint32_t v,int light){uint32_t o=0;for(int s:{0,8,16})o|=uint32_t((int(v>>s&255)*light+125)/251)<<s;return o;}
    void jobs_page(int light){
        std::fill(upper.begin(),upper.end(),shade(0x001841,light));
        for(int y=177;y<189;++y)for(int x=18;x<238;x+=3)upper[size_t(y*256+x)]=shade(0xfbdb79,light);
        for(int y:{80,120})for(int x:{63,127,191})upper[size_t(y*256+x)]=shade(0x184159,light);
    }
    void step(){state.update(upper.data(),lower.data(),ram.data(),names,&assets);}
    uint32_t at(int x,int y)const{return state.overlay[size_t(y*width+x)];}
    int first_row(int x)const{for(int y=100;y<height;++y)if(at(x,y)!=clear)return y;return height;}
    int first_column(int y)const{for(int x=205;x<width;++x)if(at(x,y)!=clear)return x;return width;}
};

// The Spanish message is 212 columns wide. It must not cover the item card, and all of its words are there.
void test_long_message_stays_beside_the_item_card() {
    constexpr int window_x = 22, window_y = 44, window_width = 212, window_height = 40;
    constexpr int word_width = 28, word_step = 33, word_count = 6;
    constexpr uint32_t item_picture = 0x4080c0;
    Page page;
    page.item_page();
    page.window(0x1000);
    page.w32(node + 0x10, static_cast<uint32_t>(window_y << 16 | window_x));
    page.w32(node + 0x14, static_cast<uint32_t>(window_height << 16 | window_width));
    page.widgets(true, true);
    page.way(panel, 4096, 7);
    page.way(pill, 4096, 7);
    page.screen(0, 0, false);
    page.fill(window_x, window_y, window_width, window_height, State::message_fill);
    for (int word = 0; word < word_count; ++word) {
        page.fill(window_x + 7 + word * word_step, 50, word_width, 7, letter);
    }
    page.fill(window_x + 7, 70, 14, 5, item_picture);

    page.step(); // what memory says now is on the screens one picture later
    const int first_card_column = page.first_column(100);
    page.step();

    const auto count_in_message = [&](uint32_t colour) {
        int count = 0;
        for (int y = 20; y < 110; ++y) {
            for (int x = 0; x < 205; ++x) {
                count += page.at(x, y) == colour ? 1 : 0;
            }
        }
        return count;
    };
    CHECK(count_in_message(letter) == word_count * word_width * 7);
    CHECK(count_in_message(item_picture) == 14 * 5);
    CHECK(first_card_column >= 207);
    for (int y = 20; y < 110; ++y) {
        for (const int x : {205, 206, 207, 210}) {
            const uint32_t pixel = page.at(x, y);
            CHECK(pixel != State::message_fill && pixel != 0xdf654d && pixel != 0x140c14);
        }
    }
}
} // namespace

int main(){
    test_long_message_stays_beside_the_item_card();
    // Which pictures are the page: the visit's record, not the widgets.
    {
        Page p;CHECK(read(p.ram.data()).page && read(p.ram.data()).item==3);
        p.w32(record,0x03000200);CHECK(!read(p.ram.data()).page);p.w32(record,0x03000201);     // the recipes
        p.w32(record+8,0x46);CHECK(!read(p.ram.data()).page);p.w32(record+8,0xffffffff);       // a loot is chosen
        p.w32(record+4,0x020a0000);CHECK(!read(p.ram.data()).page);p.w32(record+4,0x020a0002);
        p.w32(record,0x03020301);p.w32(record+4,0x104);CHECK(read(p.ram.data()).page);        // a C, made with a Magicite
        p.w32(record,0x00ff0301);CHECK(!read(p.ram.data()).page);                              // materials, nothing made
        p.w32(record,0x03000201);p.w32(record+4,0x020a0002);
        p.w32(viewer_page_memory::scene_addr,0x90003);CHECK(!read(p.ram.data()).page);
        CHECK(!read(nullptr).page);
    }
    // Lines of a description: the blank one is not drawn by the game either.
    {
        Page p;const viewer_shop::Ram r{p.ram.data()};
        const auto g=find_descriptions(r);
        CHECK(g==0x02348000 && text_lines(r,g,3)==2 && text_lines(r,g,1)==1 && text_lines(r,g,-1)==0 && text_lines(r,0,3)==0);
    }
    Page p;
    // The upper screen is still white: the shop is asked for without the game's windows, nothing lies over it.
    p.step();CHECK(p.state.page && !p.state.visible && p.state.hits.pieces.empty());
    p.item_page();
    // The message opens (6892-6897) one picture after the memory says so; its words come with the game's.
    int last=0;
    for(int size:{0x300,0x600,0x900,0xc00,0xf00,0x1000,0x1000}){
        p.window(size);p.step();
        int w=0;for(int x=0;x<205;++x)w+=p.at(x,55)!=clear;
        CHECK(w>=last && w-last<=60);last=w;
        CHECK(p.at(20,41)==clear || p.at(20,41)==State::message_fill || p.at(20,41)==0xdf654d || p.at(20,41)==0x140c14);
    }
    CHECK(last>=198);
    p.screen(96,128,true);p.step();CHECK(p.at(34,43)==letter && p.at(17,63)==0x4080c0 && p.first_row(200)==height);
    // Description and card come with the game's panel, the button with the game's (6897-6912).
    const int in[]={0,0x1aa,0x350,0x4ed,0x682,0x7fe,0x965,0xab1,0xbe3,0xcf0,0xdd9,0xe9b,0xf37,0xfa6,0xfe9,0x1000,0x1000};
    const int in_pill[]={0,0x420,0x7fe,0xb50,0xdd9,0xf74};
    int shown=0,shown_pill=0,row=height,column=width;
    for(int i=0;i<17;++i){
        p.widgets(true,true);
        p.way(panel,in[i],in[i]<4096?0x11f:7);p.way(pill,i<6?in_pill[i]:4096,i<6?0x11f:7);
        p.screen(State::left(shown,96),State::left(shown_pill,128),true);p.step();
        const int low=State::left(shown,96),top=153-5+low; // three lines: 216-24-13*3
        CHECK(p.first_row(200)==(shown?std::min(top,int(height)):int(height)));
        CHECK(p.first_column(90)==(shown?std::min(207+State::left(shown,177),int(width)):int(width)));
        CHECK(row-p.first_row(200)<=12 && column-p.first_column(90)<=20);
        row=p.first_row(200);column=p.first_column(90);
        CHECK((i<16)==p.state.hits.pieces.empty()); // nothing can be touched on the way
        if(shown_pill==0x7fe)CHECK(p.at(0,203)==0xe7a634 || p.at(0,203)==0xffcf55 || p.at(0,203)==0x652c0c);
        for(int x=0;x<8;++x)CHECK(p.at(x,203)!=0);  // no black from beyond the screen's edge
        shown=in[i];shown_pill=i<6?in_pill[i]:4096;
    }
    CHECK(row==148 && column==207);
    // L or R: the list of the jobs comes over it from the right as it lights up; the message stays readable in it.
    p.jobs_page(76);p.step();CHECK(p.at(300,20)==clear);
    p.jobs_page(160);p.step();CHECK(p.at(100,20)==clear && p.at(300,20)!=clear && p.at(34,43)==letter);
    p.jobs_page(251);p.step();
    CHECK(p.at(100,20)!=clear && p.at(34,43)!=letter);
    {int words=0;for(int y=8;y<40;++y)for(int x=10;x<112;++x)words+=p.at(x,y)==0x492923;CHECK(words==20*5);}
    for(int y=2;y<130;++y)CHECK(p.at(40,y)!=clear && p.at(40,y)!=State::message_fill);
    // B: the game empties its window at once and takes the list away nine pictures later. The words stay with the list.
    {
        Page q=p;q.fill(41,44,173,40,0x963c2c);q.step(); // empty, but still open
        {int n=0;for(int y=8;y<40;++y)for(int x=10;x<112;++x)n+=q.at(x,y)==0x492923;CHECK(n==20*5);}
        q.window(0xd00);q.screen(0,0,false);q.step();q.step();
        const auto words=[&]{int n=0;for(int y=8;y<40;++y)for(int x=10;x<112;++x)n+=q.at(x,y)==0x492923;return n;};
        CHECK(words()==20*5);
        q.window(-1);q.step();q.step();CHECK(words()==20*5);
        q.w32(viewer_page_memory::scene_addr,0x90003);q.step();CHECK(q.state.overlay.empty()); // and never come back later
        q.w32(viewer_page_memory::scene_addr,0x90002);q.step();q.step();CHECK(words()==0);
    }
    // Out (6958-6971): the message first, then the panel; the button leaves the list on the way and goes with the panel.
    p.item_page();
    for(int size:{0xd00,0xa00,0x700,0x400,0x100,-1}){p.window(size);p.screen(0,0,false);p.step();}
    shown=4096;
    for(int way:{0xf74,0xdd9,0xb50,0x7fe,0x420}){
        p.widgets(true,way>0xdd9);p.way(panel,way,0x127);p.way(pill,way,0x127);
        CHECK(read(p.ram.data()).buttons==way && read(p.ram.data()).leaving);
        p.screen(State::left(shown,96),State::left(shown,128),false);p.step();
        CHECK(p.first_row(200)==std::min(148+State::left(shown,96),int(height)));
        shown=way;
    }
    p.way(panel,0,0x63);p.screen(State::left(shown,96),State::left(shown,128),false);p.step();CHECK(p.state.visible);
    p.widgets(false,false);p.screen(96,128,false);p.step();CHECK(p.state.page && !p.state.visible);
    p.w32(record,0x03000200);p.step();CHECK(!p.state.page && p.state.overlay.empty());
    // Many values and abilities: the card begins higher, and nothing of it runs below its edge.
    {
        Page q;
        const uint32_t a=viewer_shop::item_table_addr+3*viewer_shop::item_size;
        for(int k=0;k<viewer_shop::stat_count;++k)q.w8(a+uint32_t(viewer_shop::stat_offset[size_t(k)]),5);
        for(int k=0;k<3;++k){q.w8(a+0x1b+uint32_t(k),1);q.w16(a+0x1e +2*uint32_t(k),1);}
        q.item_page();q.widgets(true,true);q.way(panel,4096,7);q.way(pill,4096,7);q.window(0x1000);q.screen(0,0,true);
        q.step();q.step();
        int first=height;for(int y=0;y<100;++y)if(q.at(300,y)!=clear){first=y;break;}
        CHECK(first>=1 && first<30 && q.at(300,145)!=clear && q.at(300,147)==clear);
        // The symbol in the second line, the one of the effect (French: "Absorption: * Element"), and only with an effect.
        const auto symbols=[&]{int n=0;for(int y=148;y<height;++y)for(int x=0;x<width;++x)n+=q.at(x,y)==0x8a5dff;return n;};
        for(int j=0;j<8;++j)q.lower[size_t((137+j)*256+40)]=0x8a5dff;
        q.step();CHECK(symbols()==0);
        q.w8(a+0x12,1);q.w32(viewer_shop::selected_item_addr,0);q.step();q.w32(viewer_shop::selected_item_addr,3);q.step();q.step();
        CHECK(symbols()==8);
    }
    // The game's button ends at column 94 in English, 109 in French (6752 and 6768 of 22 December). Wherever the text
    // passes behind it, the panel keeps the height of its lines, and the button keeps its own width and letters.
    for(const int rim:{94,109}){
        Page q;q.assets.words.language=dev_game_language::Language::french; // the button is as wide as its word
        const auto picture=[&](int low,int away){
            q.screen(low,away,false);
            for(int k=0;k<4;++k)q.fill(8,121+15*k-(k>1)*2+low,200,9,letter); // four lines, as Vitanova has
            q.fill(-away,177,rim-4,15,0xe7a634);q.fill(-away,180,rim-1,8,0xe7a634); // rounded: the text is seen in its corners
            q.fill(rim-1-away,180,1,8,0x652c0c);q.fill(rim-1-away,182,1,3,0xffcf55);q.fill(rim-away,182,1,3,0);
            for(int x=36;x<rim-6;x+=2)q.fill(x-away,180,1,7,letter);
            q.fill(5-away,180,8,6,0xffffef);
        };
        // No end of a line stands alone while its beginning is still behind the game's button.
        const auto lines_are_whole = [&] {
            constexpr uint32_t ink = 0x492923;
            constexpr int line_start_x = 19, right_of_button_x = 150, our_button_top = 194, our_button_end = 211;
            for (int y = 140; y < height; ++y) {
                const bool is_beside_our_button = y >= our_button_top && y < our_button_end;
                if (!is_beside_our_button && q.at(right_of_button_x, y) == ink && q.at(line_start_x, y) != ink) {
                    return false;
                }
            }
            return true;
        };
        // Our button stands higher on the panel than the game's: no line is half behind it either.
        const auto no_line_touches_our_button = [&] {
            constexpr uint32_t ink = 0x492923;
            constexpr int right_of_button_x = 150, our_button_top = 194, our_button_end = 211;
            for (int y = our_button_top; y < our_button_end; ++y) {
                if (q.at(right_of_button_x, y) == ink) {
                    return false;
                }
            }
            return true;
        };
        const auto pill_end=[&]{int x=0;for(int i=0;i<width;++i)if(q.at(i,203)==0xe7a634)x=i;return x;};
        q.item_page();q.window(-1);
        int before=0,wide=-1;std::vector<std::pair<int,Canvas>> coming;
        for(int i=0;i<17;++i){
            q.widgets(true,true);
            q.way(panel,in[i],in[i]<4096?0x11f:7);q.way(pill,i<6?in_pill[i]:4096,i<6?0x11f:7);
            const int low=State::left(before,96),away=State::left(i && i<7?in_pill[i-1]:i?4096:0,128);
            picture(low,away);q.step();
            CHECK(lines_are_whole());
            CHECK(no_line_touches_our_button());
            if(away && away<100)coming.push_back({away,q.state.overlay});
            const int lines=(height-24-5-(q.first_row(200)-low))/13;
            if(low<24)CHECK(lines==4);
            if(!away){if(wide<0)wide=pill_end();CHECK(pill_end()==wide && wide<rim+14);}
            before=in[i];
        }
        q.step();
        const auto settled=q.state.overlay;
        CHECK(coming.size()==5);
        for(const auto& [away,seen]:coming) // no empty button: every pixel of it is one of the settled button's
            for(int y=199;y<207;++y)for(int x=0;x<wide-away-13-4;++x)CHECK(seen[size_t(y*width+x)]==settled[size_t(y*width+x+away+13)]);
        for(int way:{0xf74,0xdd9,0xb50,0x7fe}){
            q.widgets(true,way>0xdd9);q.way(panel,way,0x127);q.way(pill,way,0x127);
            const int low=State::left(before,96),away=State::left(before,128);
            picture(low,away);q.step();
            // Every pixel is the settled page's: the panel `low` rows further down, the button `away` columns further left.
            for(int y=199;y<207;++y)for(int x=std::max(0,12-away);x<wide-away-4;++x)CHECK(q.at(x,y)==settled[size_t(y*width+x+away)]);
            for(int y=140;y<195;++y)for(int x=20;x<200;++x)if(y-low>=140)CHECK(q.at(x,y)==settled[size_t((y-low)*width+x)]);
            before=way;
        }
    }
    // No name found: the game's own screens, not a card with gaps.
    {Page q;q.w32(viewer_shop::selected_item_addr,0);q.item_page();q.step();CHECK(!q.state.page && !q.state.visible && q.state.native_pair);
     q.w32(record,0x03000200);q.step();CHECK(!q.state.native_pair);}
    std::puts("dev_window_new_item: PASS");
}
