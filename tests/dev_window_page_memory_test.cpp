// v0.4.3 memory pages: the window's page from game memory (dev_window_page_memory.hpp).
// Authored memory images only (addresses and widget kinds as measured; no game data, no captures).
#include "dev_window_page_memory.hpp"
#include "dev_bazaar_cards.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"page memory check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_page_memory;

namespace {
struct Image {
    std::vector<uint8_t> ram=std::vector<uint8_t>(ram_size,0);
    uint32_t next=0x02200000u; // where authored widget objects go
    void put(uint32_t a,uint32_t v){for(int k=0;k<4;++k)ram[a-ram_base+k]=static_cast<uint8_t>(v>>(8*k));}
    // The widget list: one object per kind (0 = an empty slot), each object's first word = its kind.
    std::vector<uint32_t> widgets(std::initializer_list<uint32_t> kinds){
        std::vector<uint32_t> objs;unsigned i=0;
        for(const uint32_t k:kinds){
            uint32_t obj=0;
            if(k){obj=next;next+=0x200;put(obj,k);put(obj+0x78,7);} // in place, not moving
            put(viewer_parts::list+4*i,obj);objs.push_back(obj);++i;
        }
        put(viewer_parts::list_count,i);
        for (unsigned place = i; place < widget_max; ++place) put(viewer_parts::list + 4 * place, 0);
        return objs;
    }
    void scene(uint32_t v){put(scene_addr,v);}
    // The part leaves a gap where it stood and stands in a place further on. The number in use stays the same.
    void move(uint32_t object, unsigned from_place, unsigned to_place) {
        put(viewer_parts::list + 4 * from_place, 0);
        put(viewer_parts::list + 4 * to_place, object);
    }
    const uint8_t* p() const{return ram.data();}
};
constexpr uint32_t R0=battle_root[0],R1=battle_root[1],R2=battle_root[2];
constexpr uint32_t list_item=0x020deb14u,box=0x020e40bcu;
constexpr uint32_t visit_record=0x02139b70u; // page, kinds of loot (dev_bazaar_cards.hpp)
void visit(Image& a,uint32_t record){            // with one entry for each kind
    a.put(visit_record,record);
    for(uint32_t i=0;i<3;++i)a.put(visit_record+8+4*i,i<(record>>8&255)?0x40+i:0xffffffffu);
}

// The Bazaar on a first visit, with the widgets, windows and places of the recording (route bz-tut, 7738-8260).
struct FirstVisit {
    using B=viewer_bazaar::Page;
    static constexpr uint32_t manager=0x02310000,node=manager+0x400,rows=0x02331000;
    static constexpr uint32_t text=0xdfd7cf,shade=0x3c1c1c,paper=0x963c2c,edge=0xef6545;
    struct Window {int x,y,w,h;};
    Image a;
    std::vector<uint32_t> upper=std::vector<uint32_t>(256*192,0xff08718au),lower=std::vector<uint32_t>(256*192,0xffa24d38u);
    std::vector<uint32_t> screen;                  // the lower screen with a window over it
    viewer_bazaar::State menu;
    FirstVisit(){a.scene(0x90002);a.put(0x021299ec,manager);}
    void list(uint32_t object,uint32_t state){a.put(object+8,rows);a.put(rows,0x020b31e8);a.put(rows+0x78,0x1f);a.put(object+0x78,state);}
    void recipes(unsigned kinds,uint32_t state=7){ // four widgets, no footer 4b yet
        const auto o=objects=a.widgets({R2,list_box,list_item,menu_list});
        a.put(o[2]+0x7c,0x4a);a.put(o[3]+menu_list_owner,box);list(o[1],state);visit(a,0xff000000u|kinds<<8);
        page(8,25);
    }
    void gap(unsigned kinds){objects=a.widgets({R2,0});visit(a,0xff000001u|kinds<<8);screen=lower=std::vector<uint32_t>(256*192,0xffa24d38u);}
    void materials(unsigned kinds){
        const auto o=objects=a.widgets({R2,box,list_item,loot_picker,list_item,loot_list,0x0210b2c0,0x0210ba24,loot_owner});
        a.put(o[2]+0x7c,0x4a);a.put(o[4]+0x7c,0x4b);a.put(o[6]+0x78,7);a.put(o[8]+0x78,0x7fc07);list(o[7],7);
        visit(a,1|kinds<<8);page(25,12);
    }
    // The list's header, the recipes' ground with its two lines, and one mark in every row's name and in the
    // description. words: how far the description is still under its place.
    void page(int header,int first,int words=0){
        lower.assign(256*192,0xffa24d38u);
        const auto dot_=[&](int x,int y,uint32_t c){if(y>=0 && y<192)lower[size_t(y)*256+size_t(x)]=0xff000000u|c;};
        for(int y=header;y<header+10;++y)dot_(6,y,0x4d1c1c);
        if(first==25){for(int y=header+24;y<=header+106;++y)dot_(233,y,y==header+24 || y==header+106?0x652c2cu:0x8e4534u);}
        for(int i=0;i<5;++i)for(int x=36;x<60;++x)dot_(x,header+first+16*i+8,text);
        for(int x=20;x<90;++x)dot_(x,130+words,text);
        screen=lower;
    }
    std::vector<uint32_t> objects;
    static constexpr uint32_t arriving=2,leaving=4; // the game's own words for the direction (dev_page_parts.hpp)
    void way(size_t part,uint32_t state,uint32_t at,uint32_t direction=arriving){
        a.put(objects[part]+0x78,state);a.put(objects[part]+0x60,direction<<16|at);
    }
    void bars(int n){
        std::fill(upper.begin(),upper.end(),0xff08718au);
        for(int i=0;i<n;++i)for(int y=23+32*i;y<41+32*i;++y)std::fill_n(upper.begin()+y*256,256,0xff69cb9au);
        for(int y=60;y<192;++y)for(int x=0;x<60;++x)if(upper[size_t(y)*256+x]==0xff08718au)upper[size_t(y)*256+x]=0xff302038u; // the wheel
    }
    // The memory of one picture and the screens of the picture before, as the game leaves them.
    void step(){menu.update(upper.data(),screen.data(),a.p(),nullptr);}
    void window(Window b,uint32_t size,uint32_t state,uint32_t drawn,bool words){
        a.put(manager,node);a.put(node+0x274,node);a.put(node+0x270,6);a.put(node+0x320,0xffffffffu);
        a.put(node+0x10,uint32_t(b.y)<<16|uint32_t(b.x));a.put(node+0x14,uint32_t(b.h)<<16|uint32_t(b.w));
        a.put(node+0x1a8,size);a.put(node+0x288,state);
        screen=lower;
        const int w=b.w*int(drawn)/4096,h=b.h*int(drawn)/4096,x0=b.x+(b.w-w)/2,y0=b.y+(b.h-h)/2;
        for(int y=y0+1;y<y0+h;++y)for(int x=x0+1;x<x0+w;++x)
            screen[size_t(y)*256+x]=0xff000000u|(x==x0+1 || y==y0+1 || x>=x0+w-2 || y>=y0+h-2?0u:x==x0+2 || y==y0+2?edge:paper);
        if(words)for(int line=0;line<(b.h-8)/16;++line)for(int x=b.x+8;x<b.x+b.w-8;++x){
            screen[size_t(b.y+8+16*line)*256+x]=0xff000000u|text;screen[size_t(b.y+9+16*line)*256+x]=0xff000000u|shade;}
    }
    void closed(){a.put(manager,0);screen=lower;}
    uint32_t dot(int x,int y)const{return menu.canvas[size_t(y*384+x)];}
};

// The way out of the materials with B, from the memory pictures 5283 to 5299. The parts leave the game's list one after the
// other: the picker first, then the owner and the words, the list last. The description sinks out once. In the window it was
// gone at once, and came back whole for nine pictures while the list was still on its way (5284, 5292 to 5300).
void test_materials_leave_once() {
    constexpr size_t back = 2, picker = 3, words = 6, list = 7, owner = 8;
    constexpr uint32_t moving = 0x107, left_behind = 3;
    constexpr int description_x = 30, description_top = 175, description_end = 214;
    FirstVisit visit;
    visit.bars(2);
    visit.materials(2);
    visit.step();
    visit.step();
    const auto description_row = [&] {
        for (int y = description_top; y < description_end; ++y) {
            if (visit.dot(description_x, y) == 0x573023) return y;
        }
        return description_end; // nothing of it to be seen
    };
    const auto close = [&](size_t part) { visit.a.put(viewer_parts::list + 4 * uint32_t(part), 0); };
    const int in_place = description_row();
    CHECK(in_place < description_end && !visit.menu.hits.pieces.empty());

    close(picker);
    visit.a.put(viewer_parts::list_count, 8); // the owner stands behind the count now
    visit.step();
    CHECK(description_row() == in_place && visit.menu.hits.pieces.empty());

    struct Moment { uint32_t list_way, words_way; };
    constexpr uint32_t gone = 0;
    constexpr Moment moments[] = {{4096, 4096}, {4073, 3956}, {4006, 3545}, {3895, 2896}, {3739, 2046}, {3545, 1056},
                                  {3312, gone}, {3043, gone}, {2737, gone}, {2405, gone}, {2046, gone}, {1666, gone},
                                  {1261, gone}, {848, gone}, {426, gone}};
    int row = in_place;
    Moment on_screen{4096, 4096}; // the lower screen shows the memory of the picture before
    for (const Moment& moment : moments) {
        visit.way(list, moving, moment.list_way, FirstVisit::leaving);
        for (const size_t part : {back, words}) {
            visit.way(part, moment.words_way ? moving : left_behind, moment.words_way, FirstVisit::leaving);
        }
        if (moment.list_way == 3043) {
            close(owner);
            close(words);
            visit.a.put(viewer_parts::list_count, 6); // and now the list does
        }
        const int list_down = viewer_parts::rows_to_go(int(on_screen.list_way), 167);
        const int words_down = viewer_parts::rows_to_go(int(on_screen.words_way), 96);
        visit.page(25 + list_down, 12, words_down);
        on_screen = moment;
        visit.step();
        const int now = description_row();
        CHECK(visit.menu.visible && now >= row && now - row <= 20);
        row = now;
    }
    CHECK(row == description_end);
}

// On the upper screen a bright border stands round the slot that the materials are chosen for. Ours has it too, round the
// same slot. After L or R memory names the new slot one picture before the screen shows it (5165, 5166).
void test_slot_being_filled_has_its_border() {
    constexpr uint32_t border = 0x00ebcb;
    constexpr size_t words = 6;
    constexpr int slots = 3, between_name_and_grades = 296;
    constexpr int first_slot_top = 34, slot_height = 34, from_slot_to_slot = 36;
    FirstVisit visit;
    visit.materials(slots);
    const auto screen_shows = [&](int slot) { // -1: no border, as while the page comes or goes
        visit.bars(slots);
        if (slot < 0) return;
        for (const int row : {19, 20, 21, 42, 43, 44}) {
            std::fill_n(visit.upper.begin() + (row + 32 * slot) * 256, 256, 0xff000000u | border);
        }
    };
    const auto memory_names = [&](int slot) {
        visit.a.ram[visit.objects[words] - ram_base + 0x1c9] = static_cast<uint8_t>(slot);
    };
    const auto has_border = [&](int slot) {
        const int top = first_slot_top + from_slot_to_slot * slot;
        const int bottom = top + slot_height - 1;
        int rows = 0;
        for (const int row : {top - 1, top, bottom, bottom + 1}) {
            rows += (visit.dot(between_name_and_grades, row) & 0xffffff) == border;
        }
        CHECK(rows == 0 || rows == 4); // whole or not at all
        return rows == 4;
    };
    const auto only_slot_with_border = [&] {
        int found = -1;
        for (int slot = 0; slot < slots; ++slot) {
            if (!has_border(slot)) continue;
            CHECK(found < 0);
            found = slot;
        }
        return found;
    };

    screen_shows(-1);
    memory_names(0);
    visit.step();
    visit.step();
    CHECK(visit.menu.visible && only_slot_with_border() == -1);

    screen_shows(0);
    visit.step();
    CHECK(only_slot_with_border() == 0);
    for (int slot = 1; slot < slots; ++slot) {
        memory_names(slot);
        visit.step();
        CHECK(only_slot_with_border() == slot - 1);
        screen_shows(slot);
        visit.step();
        CHECK(only_slot_with_border() == slot);
    }

    screen_shows(-1);
    visit.step();
    CHECK(only_slot_with_border() == -1);
}

// "Y Remove" leaves before the list does: on the DS it slides out to the left, 5278 to 5282. Ours goes down over the lower
// edge of the card in the same pictures. It must not be gone at the first of them.
void test_remove_button_slides_out() {
    constexpr size_t remove = 4;
    constexpr uint32_t moving = 0x107, away = 3;
    constexpr uint32_t outline = 0x68401f, face = 0xe7a634;
    constexpr int column = 326; // right of the word
    constexpr int rest_top = 188, card_bottom = 214;
    FirstVisit visit;
    visit.materials(3);
    visit.bars(3);
    const auto top = [&] {
        for (int y = rest_top - 4; y < card_bottom; ++y) {
            if ((visit.dot(column, y) & 0xffffff) == outline) return y;
        }
        return card_bottom;
    };

    // The black round of the letter Y with a white face, where the button stands on the DS.
    std::fill_n(visit.lower.begin() + 172 * 256 + 7, 6, 0xff000000u);
    visit.lower[173 * 256 + 9] = 0xffffffefu;
    visit.screen = visit.lower;
    visit.step();
    visit.step();
    CHECK(visit.menu.visible && top() == rest_top && (visit.dot(column, 196) & 0xffffff) == face);

    // Memory is one picture ahead: the button still stands in the picture in which its way begins.
    visit.way(remove, moving, 3945, FirstVisit::leaving);
    visit.step();
    CHECK(top() == rest_top);

    visit.page(25, 12); // off its place on the DS: the letter is no longer found there
    int before = rest_top;
    for (const uint32_t way : {3545u, 2150u, 1056u}) {
        visit.way(remove, moving, way, FirstVisit::leaving);
        visit.step();
        CHECK(top() > before && top() < card_bottom);
        before = top();
    }
    visit.way(remove, away, 1056, FirstVisit::leaving);
    visit.step();
    CHECK(top() == card_bottom);
    visit.step();
    CHECK(top() == card_bottom);
}

// A page is known wherever its part stands in the game's list of 28 places.
void test_any_place() {
    Reader reader;
    Image image;
    image.scene(0x00090002u);

    const auto bazaar = image.widgets({R2, list_box, list_item, menu_list, list_item});
    image.put(bazaar[3] + menu_list_owner, loot_owner);
    image.move(bazaar[3], 3, 20);
    CHECK(reader.read(image.p()).page == Page::bazaar);

    const uint32_t clan_part = image.widgets({R2, box, clan_menu})[2];
    image.move(clan_part, 2, 27);
    CHECK(reader.read(image.p()).page == Page::clan);
    CHECK(reader.read(image.p()).widgets == 3);

    // The word behind the last place belongs to another list of the game.
    image.move(clan_part, 27, 28);
    CHECK(reader.read(image.p()).page == Page::other);
}
}

int main(){
    test_materials_leave_once();
    test_slot_being_filled_has_its_border();
    test_remove_button_slides_out();
    test_any_place();
    {   // Shop and Clan Loot share the Bazaar's list classes. The two Bazaar footer IDs guard both.
        using B=viewer_bazaar::Page;
        Image a;a.scene(0x90002);
        auto objects=a.widgets({R2,box,list_item,loot_picker,list_item,loot_list,loot_owner,0x0210ba24,0x0210b2c0});
        a.put(objects[2]+0x7c,0x4a);a.put(objects[4]+0x7c,0x4b);
        visit(a,0x301);
        const uint32_t manager=0x02310000,node=manager+0x400;
        a.put(0x021299ec,manager);
        const uint32_t list=0x02320000;
        a.put(objects[7]+8,list);a.put(list,0x020b31e8);a.put(objects[7]+0x78,7);a.put(list+0x78,0x1f);
        CHECK(viewer_bazaar::read(a.p()).page==B::materials);
        for(const uint32_t shop:{0u,0x401u,0x302u}){visit(a,shop);CHECK(viewer_bazaar::read(a.p()).page==B::none);} // ordinary trade
        visit(a,0x301);
        std::vector<uint32_t> lower(256*192),upper(256*192);
        viewer_bazaar::State menu;
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(!menu.visible && menu.hits.pieces.empty()); // No empty card before the list is on the screen.
        for(int y=25;y<35;++y)lower[y*256+6]=0x4d1c1c;
        lower[39*256+37]=0x6d6965;lower[39*256+189]=0xffffe7;lower[39*256+210]=0xffef00;
        for(int line=0;line<3;++line)for(int dy=0;dy<12;++dy)lower[(133+15*line+dy)*256+100]=0xdfd7cf;
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.visible && !menu.hits.pieces.empty());
        auto pixel=[&](int x,int y){return menu.canvas[y*384+x];};
        CHECK(pixel(43,71)==0x78664e && pixel(153,71)==0x573023 && pixel(175,71)==0xffef00);
        CHECK(pixel(107,175)==0x573023 && pixel(107,212)==0x573023); // First and last ink of a three-line description.
        a.put(objects[6]+0x78,0x107);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.visible && menu.hits.pieces.empty());a.put(objects[6]+0x78,7);
        a.put(manager,node);a.put(node+0x274,node);a.put(node+0x270,0x16);a.put(node+0x288,7);
        a.put(node+0x10,0x00440031);a.put(node+0x14,0x0038009d);
        a.put(node+0x318,2);a.put(node+0x320,0x001c001b);a.put(node+0x31c,0x10001);
        CHECK(viewer_bazaar::read(a.p()).page==B::transition);
        a.put(0x021299f0,node);CHECK(viewer_bazaar::read(a.p()).marked_answer==1);
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        auto touch=[&](int x,int y){return viewer_clan::touch(menu.hits,384,216,x,y);};
        CHECK(touch(28,130).y==192+89 && touch(28,148).y==192+105);
        CHECK(touch(35,75).y==-1 && touch(349,194).y==-1); // Nothing behind the question handles taps.
        const auto cancel=menu.canvas;a.put(node+0x31c,0);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(viewer_bazaar::read(a.p()).marked_answer==0 && menu.canvas!=cancel);
        a.put(node+0x1a8,0x1000);a.put(node+0x288,4);const auto last=menu.canvas;menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.canvas==last && menu.hits.pieces.empty());
        a.put(node+0x14,0);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(!menu.visible && menu.hits.pieces.empty()); // A window without a size cannot be shown: the game's screen.
        {   // "Clear selections and return to the shop?": the same window, wider. It keeps the page, and it grows and
            // shrinks with the game's own window (it used to drop the page for the bare DS screen).
            for(const int left:{33,49}){ // buying at 49, leaving further left: words and answers follow the window
                const int w=left==33?190:157;
                std::vector<uint32_t> words=lower;
                const auto ink=[&](int x,int y,uint32_t p){words[size_t(y)*256+size_t(x)]=p;};
                ink(left+4,72,0xdfd7cf);ink(left+w-2,87,0xdfd7cf);        // first and last ink of the message
                ink(left+8,102+7,0xffcf55);ink(left+19,86+5,0xdfd7cf);ink(left+19,102+5,0xffcf6d); // pointer at No
                const int answer_end=left==33?81:65;                      // "Interrumpir y salir." has 81 columns
                ink(left+18+answer_end,86+5,0xdfd7cf);
                a.put(manager,0);a.put(0x021299f0,0);
                viewer_bazaar::State ask;
                ask.update(upper.data(),lower.data(),a.p(),nullptr);
                CHECK(ask.visible && !ask.hits.pieces.empty());
                const auto page=ask.canvas;
                a.put(manager,node);a.put(node+0x10,0x00440000u|uint32_t(left));a.put(node+0x14,0x00380000u|uint32_t(w));
                a.put(node+0x31c,0x10001);a.put(node+0x288,1);
                const auto changed=[&]{ // the part of the page that differs: x0, y0, x1, y1
                    std::array<int,4> r{384,216,-1,-1};
                    for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(ask.canvas[size_t(y*384+x)]!=page[size_t(y*384+x)])
                        r={std::min(r[0],x),std::min(r[1],y),std::max(r[2],x),std::max(r[3],y)};
                    return r;
                };
                int before=0;
                for(const uint32_t size:{768u,1536u,2304u,3072u,3840u,4096u}){
                    a.put(node+0x1a8,size);ask.update(upper.data(),lower.data(),a.p(),nullptr);
                    const auto r=changed();
                    CHECK(ask.visible && ask.hits.pieces.empty() && r[2]>=0 && ask.messages.has(node));
                    CHECK(r[0]>=12 && r[1]>=104 && r[2]<215 && r[3]<172 && r[2]-r[0]>before); // only the window, growing
                    before=r[2]-r[0];
                }
                a.put(node+0x288,7);a.put(0x021299f0,node);
                ask.update(upper.data(),words.data(),a.p(),nullptr);
                const auto dot=[&](int x,int y){return ask.canvas[size_t(y*384+x)];};
                CHECK(viewer_bazaar::read(a.p()).page==B::question && viewer_bazaar::read(a.p()).marked_answer==1);
                CHECK(dot(19,112)==0xdfd7cf && dot(19+w-6,127)==0xdfd7cf);        // the whole line of words
                CHECK(dot(25,152)==0xffcf55 && dot(36,132)==0xffefcd && dot(36,150)==0xffcf6d); // both answers, pointer at No
                CHECK(dot(35+answer_end,132)==0xffefcd);                          // and the long one to its end
                CHECK(viewer_clan::touch(ask.hits,384,216,28,130).x==left+14 && viewer_clan::touch(ask.hits,384,216,28,148).y==192+105);
                for(int y=0;y<216;++y)for(int x=218;x<384;++x)CHECK(dot(x,y)==page[size_t(y*384+x)]); // the chosen materials stay
                const auto question=ask.canvas;
                CHECK(ask.messages.has(node));
                a.put(node+0x270,0x56);                                           // as measured from the answer on
                a.put(node+0x288,4);ask.update(upper.data(),words.data(),a.p(),nullptr);
                CHECK(ask.canvas==question && ask.hits.pieces.empty());           // answered, not closing yet
                before=400;
                for(const uint32_t size:{3328u,2560u,1792u,1024u,256u}){
                    a.put(node+0x1a8,size);ask.update(upper.data(),words.data(),a.p(),nullptr);
                    const auto r=changed();CHECK(ask.visible && r[2]-r[0]<before && ask.messages.has(node));before=r[2]-r[0];
                }
                a.put(node+0x1a8,0);ask.update(upper.data(),words.data(),a.p(),nullptr);
                CHECK(ask.visible && ask.canvas==page);                           // the page as it was
                a.put(node+0x270,0x16);
            }
            a.put(node+0x270,0x26);CHECK(viewer_bazaar::read(a.p()).page==B::materials && viewer_bazaar::read(a.p()).notices.count==1);a.put(node+0x270,0x16);
            a.put(node+0x10,0x00440021);a.put(node+0x14,0x003800d0); // words too wide for our own question: the game's window as it is
            CHECK(viewer_bazaar::read(a.p()).page==B::materials && viewer_bazaar::read(a.p()).notices.all[0].box.w==208);
        }
        a.put(manager,0);a.put(objects[3],list_box);a.put(objects[5],0);a.put(objects[6],0);
        CHECK(viewer_bazaar::read(a.p()).page==B::recipes);
        a.put(objects[1],clan_menu);CHECK(viewer_bazaar::read(a.p()).page==B::none);
        {   // The recipe list again after a purchase: footer 49 stays, and the game's record of the visit is still open.
            Image p;p.scene(0x90002);
            auto o=p.widgets({R2,list_box,list_item,menu_list,list_item});
            const uint32_t boxes=0x02330000,rows=0x02331000;
            p.put(boxes,0);p.put(0x021299ec,boxes);visit(p,0xff000300u);
            p.put(o[2]+0x7c,0x4a);p.put(o[4]+0x7c,0x49);p.put(o[3]+menu_list_owner,loot_owner);
            p.put(o[1]+8,rows);p.put(rows,0x020b31e8);p.put(rows+0x78,0x1f);p.put(o[1]+0x78,0x107);
            CHECK(viewer_bazaar::read(p.p()).page==B::recipes && !viewer_bazaar::read(p.p()).takes_buttons); // sliding in
            p.put(o[1]+0x78,7);
            CHECK(viewer_bazaar::read(p.p()).page==B::recipes && viewer_bazaar::read(p.p()).takes_buttons);
            // A later visit: the list comes 16 pictures before the record is filled (second visit, 7116-7131).
            visit(p,0xff000300u);for(unsigned i=0;i<3;++i)p.put(0x02139b78+4*i,0xffffffffu);
            CHECK(viewer_bazaar::read(p.p()).page==B::recipes && viewer_bazaar::read(p.p()).loot_kinds==0);
            p.put(o[3]+menu_list_owner,box);CHECK(viewer_bazaar::read(p.p()).page==B::none); // a list of the shop's own
            p.put(o[3]+menu_list_owner,loot_owner);p.put(rows+0x78,0x20);CHECK(viewer_bazaar::read(p.p()).page==B::none);p.put(rows+0x78,0x1f);
            visit(p,0xff000301u);
            // The new item's own page has the same footer and no list.
            auto q=p.widgets({R2,0x021078a0,list_item,0x02108378,list_item});
            p.put(q[2]+0x7c,0x4a);p.put(q[4]+0x7c,0x49);CHECK(viewer_bazaar::read(p.p()).page==B::none);
        }
    }
    {   // First visit: the recipe page has four widgets. Its card is there, also for a recipe with one or two kinds.
        for(unsigned kinds=1;kinds<=3;++kinds){
            FirstVisit f;f.bars(int(kinds));f.recipes(kinds);f.step();
            CHECK(viewer_bazaar::read(f.a.p()).page==FirstVisit::B::recipes && viewer_bazaar::read(f.a.p()).takes_buttons);
            CHECK(f.menu.visible && !f.menu.hits.pieces.empty());
            for(int row=0;row<3;++row)CHECK((f.dot(300,38+36*row)==0x69cb9a)==(row<int(kinds)));
            // Clean paper where the DS has no row: nothing of its background, no wheel.
            for(int y=33+36*int(kinds);y<142;++y)for(int x=224;x<370;++x)CHECK(f.dot(x,y)==0x176870);
        }
        {   // The greyed Back of the first visit, with its arrow; and no empty button while the game's own is away.
            FirstVisit f;f.bars(2);f.recipes(2);f.step();
            CHECK(f.dot(345,195)==f.dot(330,195));
            for(const auto& [x,y,p]:std::initializer_list<std::array<uint32_t,3>>{{233,172,0},{238,172,0},{235,171,0x555549},{235,173,0x7d7d75},{243,177,0x612c10},{243,180,0x3c1408}})
                f.lower[size_t(y)*256+x]=0xff000000u|p;
            f.screen=f.lower;f.step();
            CHECK(f.dot(345,190)==0xb79556 && f.dot(357,195)==0x612c10 && f.dot(357,198)==0x3c1408);
        }
        FirstVisit f;f.bars(3);f.recipes(3);f.step();
        // The cursor goes to a recipe with two kinds: the memory is one picture ahead of the screens, both ways.
        visit(f.a,0xff000200u);f.step();CHECK(f.dot(300,116)==0x176870);
        f.bars(2);f.step();CHECK(f.dot(300,78)==0x69cb9a && f.dot(300,116)==0x176870);
        visit(f.a,0xff000300u);f.step();CHECK(f.dot(300,116)==0x176870);
        f.bars(3);f.step();CHECK(f.dot(300,116)==0x69cb9a);
    }
    {   // The box with the recipe's name comes up under the chart between the two pages (first visit, 8008-8012): the
        // DS shows it from row 186, 178, 170, 162 and 154 on. Ours comes the same way, whole rows, never a box in
        // place with half its words; and it goes down again the same way.
        FirstVisit f;f.bars(2);f.recipes(2);f.step();
        const auto box_=[&](int first,bool long_name){
            f.bars(2);
            for(int y=first-6;y<192;++y)for(int x=0;x<256;++x)f.upper[size_t(y)*256+x]=y==first-1?0xffba6141u:y<first?0xffba5138u:0xff924138u;
            if(first+10<192)for(int x=30;x<(long_name?120:70);++x)f.upper[size_t(first+10)*256+x]=0xffdfd7cfu; // the name
        };
        for(const bool long_name:{false,true}){
            const int place=long_name?130:142,word=long_name?136:153;
            int last_row=70;
            for(const int first:{186,178,170,162,154,162,170,178,186}){
                box_(first,long_name);f.gap(2);f.step();CHECK(f.menu.visible);
                const int low=first-154,top=place+low;
                if(top+3<173 && first<186)CHECK(f.dot(300,top+1)==0x924138 && (long_name || f.dot(300,top-1)==0x176870));
                if(!long_name)CHECK((f.dot(300,170)==0x924138)==(low<=24));
                if(word+low<172 && first+10<192)CHECK(f.dot(250,word+low)==0xdfd7cf);
                int row=60;while(f.dot(300,row)!=0x0a555f)++row; // the first kind's lower edge
                ++row;while(f.dot(300,row)!=0x0a555f)++row;      // the second kind's upper edge: it draws near, not jumps
                CHECK(std::abs(row-last_row)<=4);last_row=row;
            }
        }
    }
    {   // The item's grade boxes are 26 rows high on the DS, the last ones their lower edge. All of them are shown, with
        // the box's own red under them; a long name above them loses nothing either.
        for(const bool long_name:{false,true}){
            FirstVisit f;f.bars(3);f.materials(3);
            for(int y=153;y<192;++y)for(int x=0;x<256;++x)f.upper[size_t(y)*256+x]=y==153?0xffba6141u:0xff924138u;
            for(int y=155;y<181;++y)for(int x=188;x<249;++x)f.upper[size_t(y)*256+x]=0xffc06040u+uint32_t(y);
            for(int y=160;y<173;++y)for(int x=30;x<(long_name?142:70);++x)f.upper[size_t(y)*256+x]=0xffdfd7cfu; // the longest name
            f.step();
            const int top=long_name?145:144,name=long_name?132:149;
            for(int y=0;y<26;++y)for(int x=0;x<61;++x)CHECK(f.dot(306+x,top+y)==0xc06040u+155u+uint32_t(y));
            for(int x=306;x<367;++x)CHECK(f.dot(x,top+26)==0x924138);
            for(int y=0;y<13;++y)for(int x=0;x<(long_name?112:40);++x)CHECK(f.dot(246+x,name+y)==0xdfd7cf);
            for(int x=240;x<360;++x)CHECK(f.dot(x,(long_name?130:142))==0x61362d); // over the rows of loot nothing is laid
        }
    }
    {   // Every instruction box of the first visit, in the order and at the sizes of the recording. The page stays, the
        // box opens and closes with the game's, its words are whole, and it closes to the very page it opened over.
        const FirstVisit::Window boxes[]={{29,76,198,40},{26,68,204,56},{33,76,189,40}};
        for(int k=0;k<3;++k){
            FirstVisit f;f.bars(2);
            if(k)f.materials(2);else f.recipes(2);
            f.step();const auto page=f.menu.canvas;const auto b=boxes[k];
            const auto changed=[&]{
                std::array<int,4> r{384,216,-1,-1};
                for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(f.dot(x,y)!=page[size_t(y*384+x)])
                    r={std::min(r[0],x),std::min(r[1],y),std::max(r[2],x),std::max(r[3],y)};
                return r;
            };
            uint32_t last=0;int width=-400;
            for(const uint32_t size:{0x300u,0x600u,0x900u,0xc00u,0xf00u,0x1000u}){
                f.window(b,size,0,last,false);f.step();last=size;
                const auto r=changed();
                CHECK(f.menu.visible && f.menu.hits.pieces.empty() && r[2]-r[0]>=width && r[2]<220);
                width=r[2]-r[0];
            }
            f.window(b,0x1000,2,0x1000,true);f.step();
            const auto r=changed();
            CHECK(r[2]-r[0]+1==b.w && r[3]-r[1]+1==b.h && r[0]>=11 && r[1]>=34 && r[3]<214);
            for(int line=0;line<(b.h-8)/16;++line)for(int x=8;x<b.w-8;++x)
                CHECK(f.dot(r[0]+x,r[1]+8+16*line)==FirstVisit::text && f.dot(r[0]+x,r[1]+9+16*line)==FirstVisit::shade);
            // A tap on the box is a tap on the game's box; behind it nothing answers.
            const auto t=viewer_clan::touch(f.menu.hits,384,216,r[0]+20,r[1]+10);
            CHECK(t.x==b.x+20 && t.y==192+b.y+10);
            CHECK(viewer_clan::touch(f.menu.hits,384,216,350,196).y<0 && viewer_clan::touch(f.menu.hits,384,216,40,60).y<0);
            // What changes outside the box shows at once (a material chosen: its row turns orange, 8256).
            f.upper[size_t(30)*256+175]=0xfffbba41u;f.step();CHECK(f.dot(300,40)==0xfbba41 && f.dot(r[0]+8,r[1]+8)==FirstVisit::text);
            f.upper[size_t(30)*256+175]=0xff69cb9au;
            last=0x1000;width=400;
            for(const uint32_t size:{0xd00u,0xa00u,0x700u,0x400u,0x100u}){
                f.window(b,size,4,last,last==0x1000);f.step();last=size;
                const auto c=changed();CHECK(f.menu.visible && c[2]-c[0]<=width);width=c[2]-c[0];
            }
            f.window(b,0x100,4,0x100,false);f.a.put(FirstVisit::manager,0);f.step();
            f.closed();f.step();
            CHECK(f.menu.visible && f.menu.canvas==page && !f.menu.hits.pieces.empty());
        }
    }
    {   // A window of another kind, size or language keeps the page too, also one with answers and one that is there
        // from the page's first picture: the rows under it are then left out instead of showing pieces of it.
        FirstVisit f;f.bars(2);f.materials(2);f.step();const auto page=f.menu.canvas;
        f.window({10,60,236,72},0x1000,7,0x1000,true);
        f.a.put(FirstVisit::node+0x270,0x26);f.a.put(FirstVisit::node+0x318,2);f.a.put(FirstVisit::node+0x320,0x001c001b);
        f.step();f.step();
        CHECK(viewer_bazaar::read(f.a.p()).page==FirstVisit::B::materials && f.menu.visible && f.menu.canvas!=page);
        CHECK(f.dot(20,38)==page[38*384+20] && f.dot(12+8,102+8)==FirstVisit::text && f.dot(12+227,102+8)==FirstVisit::text);
        f.closed();f.step();f.step();CHECK(f.menu.canvas==page);
        FirstVisit g;g.bars(2);g.materials(2);g.window({26,68,204,56},0x1000,2,0x1000,true);g.step();g.step();
        CHECK(g.menu.visible && g.dot(45,69+8)==0x573023);                  // the first row, above the window
        g.closed();g.step();g.step();CHECK(g.menu.canvas==page);
    }
    {   // First visit: the upper screen comes out of black after the list (7717-7729). The rows come with it, out of
        // our own panel: no black and no half-dark text blocks in between (7718: the ground is 080c08, 7724: 417d61).
        FirstVisit f;f.bars(2);f.recipes(2);f.step();const auto full=f.menu.canvas;const auto upper=f.upper;
        int last=-1;
        for(int k=0;k<=16;++k){
            for(size_t i=0;i<upper.size();++i){
                uint32_t c=0;for(int b=0;b<24;b+=8)c|=((upper[i]>>b&255)*uint32_t(k)/16&~3u)<<b;
                f.upper[i]=0xff000000u|(k==16?upper[i]:c);
            }
            f.step();
            const auto at=[&](int x,int y,int b){return int(f.dot(x,y)>>b&255);};
            CHECK(at(300,40,8)>=0x68 && at(300,40,8)>=last && at(300,40,8)-last<16+(k?0:200)); // even steps, none dark
            last=at(300,40,8);
            for(int y=33;y<174;++y)for(int x=222;x<372;++x)CHECK(at(x,y,8)>=0x50);
        }
        CHECK(f.menu.canvas==full);
    }
    {   // Left while it is still coming in: the materials go back from where they are, not from their full place, and
        // the recipes that were there before do not come back for a picture.
        FirstVisit f;f.bars(2);f.recipes(2);f.step();f.step();
        f.way(1,0x127,533);f.page(8-106,25,36);f.step();f.gap(2);f.step();f.step();
        f.materials(2);
        const auto top=[&]{for(int y=34;y<173;++y)if(f.dot(44,y)==0x573023)return y;return 400;};
        int at=400;
        for(const auto& p:{std::array<int,2>{1261,133},{1858,105},{2405,80},{2896,57}}){
            f.way(7,0x107,uint32_t(p[0]));f.way(6,0x107,uint32_t(p[0]));f.way(2,0x107,uint32_t(p[0]));f.page(25+p[1],12,60);f.step();
            CHECK(top()<=at);at=top();
        }
        CHECK(at==69+8+57);
        f.materials(2);f.step();f.step(); // it stands
        f.a.put(0x02130fc8+4*3,0);f.a.put(0x02130fc8+4*8,0); // leaving, the picker and the owner are gone already
        f.step();CHECK(f.menu.visible && f.menu.hits.pieces.empty()); // still in place, and no longer to be touched
        for(const auto& p:{std::array<int,2>{4060,0},{3956,2},{3784,5},{3545,10},{2896,17},{2405,57},{1858,80},{1261,105},{638,133},{0,167}}){
            // Half way out the parts are gone from the game's list, and the picture still slides (7437 to 7443).
            if(p[0]<=2405){f.a.widgets({R2,0});visit(f.a,0xff000001u|2<<8);}
            else for(const size_t part:{7u,6u,2u})f.way(part,0x107,uint32_t(p[0]),FirstVisit::leaving);
            f.page(25+p[1],12,60);f.step();
            CHECK(f.menu.visible && (69+8+p[1]<174?top()==69+8+p[1]:top()==400));at=top(); // where the DS list is
            // The bar goes up as many rows (DS pictures 5286 to 5290) and leaves the paper behind.
            for(int y=34;y<55;++y)CHECK(f.dot(130,y)==(y+p[1]<55?0x854631u:y+p[1]==55?0x653224u:0xe9cd95u) || y+p[1]==34);
        }
        CHECK(at==400);f.gap(2);f.step();f.step();
        CHECK(f.menu.visible && f.menu.hits.pieces.empty());
        for(int y=34;y<173;++y)for(int x=14;x<214;++x)CHECK(f.dot(x,y)==0xe9cd95);
    }
    {   // First visit, 7700-7716: the list comes in before the game has filled in the visit's record, and the owner
        // word behind the list is left over from another object. Both readers know the page from its first picture,
        // so the 16:9 view keeps the game's pieces at their DS places while they slide.
        FirstVisit f;f.recipes(2,0x11f);f.a.put(f.objects[1]+0x60,0);f.way(2,0x10f,0);
        for(uint32_t i=0;i<12;++i)f.a.put(0x02139b68u+4*i,0);
        viewer_page_memory::Reader reader;
        CHECK(reader.read(f.a.p()).page==viewer_page_memory::Page::bazaar);
        CHECK(viewer_bazaar::read(f.a.p()).page==FirstVisit::B::recipes && viewer_bazaar::read(f.a.p()).loot_kinds==0);
        std::fill(f.upper.begin(),f.upper.end(),0xffc3d392u);              // the upper screen still has the shop's page
        const int in[][3]={{0,-300,300},{533,-300,300},{1056,-107,36},{1567,-89,30},{2046,-73,25},{2490,-57,19},{2896,-43,15},
                           {3248,-30,10},{3545,-20,7},{3784,-11,4},{3956,-5,2},{4060,-2,1}};
        int last_mark=0,last_words=400,last_above=216;
        for(const auto& p:in){
            f.way(1,0x107,uint32_t(p[0]));f.way(2,p[0]<3900?0x107:7,uint32_t(std::min(p[0],3956)));f.page(8+p[1],25,p[2]);f.step();
            CHECK(f.menu.visible && f.menu.hits.pieces.empty());
            for(int y=34;y<173;++y)for(int x=222;x<372;++x)CHECK(f.dot(x,y)==0x176870);  // no chart yet: clean panel
            int low=0;for(int y=34;y<174;++y)if(f.dot(44,y)==0x573023)low=y;
            CHECK(low>=last_mark && low-last_mark<=(last_mark?24:60));last_mark=low;
            int words=400;for(int y=213;y>=175;--y)if(f.dot(30,y)==0x573023)words=y;
            CHECK(words<=last_words);last_words=words;
            // The whole card comes down over the shop on the same way, in one go, and the rest shows the shop.
            const int above=f.menu.above;
            CHECK(above<=last_above && last_above-above<=30);last_above=above;
            if(above)for(int y=0;y<216;y+=5)for(int x=0;x<384;x+=7)
                CHECK(f.menu.overlay[size_t(y*384+x)]==(y+above<216?f.dot(x,y+above):viewer_bazaar::State::clear));
        }
        CHECK(last_above<=8);
        CHECK(last_mark>=147 && last_words<400);
        f.recipes(2);for(uint32_t i=0;i<3;++i)f.a.put(visit_record+8+4*i,0xffffffffu); // 7712: the record, no kinds in it yet
        f.step();f.step();CHECK(f.menu.visible && !f.menu.above && f.dot(300,40)==0x176870);
        f.recipes(2);f.bars(2);f.step();f.step();
        FirstVisit g;g.bars(2);g.recipes(2);g.step();g.step();CHECK(f.menu.canvas==g.menu.canvas);
        // The shop's own lists have more parts, or another list; a visit that is over has none.
        f.a.widgets({R2,list_box,list_item,menu_list,list_item});visit(f.a,0);
        CHECK(reader.read(f.a.p()).page!=viewer_page_memory::Page::bazaar);
    }
    {   // Two windows at once. From the page's first picture: no row shows a piece of either window.
        FirstVisit f;f.bars(2);f.materials(2);f.step();const auto page=f.menu.canvas;
        const auto two=[&](FirstVisit& g,FirstVisit::Window a,FirstVisit::Window b){
            g.window(b,0x1000,2,0x1000,true);const auto low=g.screen;
            const auto second=FirstVisit::node+0x800;
            for(uint32_t o=0;o<0x324;o+=4)g.a.put(second+o,viewer_page_memory::Mem{g.a.p()}.u32(FirstVisit::node+o));
            g.window(a,0x1000,2,0x1000,true);
            for(int y=b.y;y<b.y+b.h;++y)for(int x=b.x;x<b.x+b.w;++x)g.screen[size_t(y)*256+x]=low[size_t(y)*256+x];
            g.a.put(FirstVisit::node+4,second);g.a.put(second,FirstVisit::node);g.a.put(second+4,0);g.a.put(second+0x274,second);
        };
        FirstVisit g;g.bars(2);g.materials(2);two(g,{30,40,180,30},{40,96,170,30});g.step();g.step();
        CHECK(viewer_bazaar::read(g.a.p()).notices.count==2 && g.menu.visible);
        CHECK(g.menu.messages.has(FirstVisit::node) && g.menu.messages.has(FirstVisit::node+0x800));
        for(int y=69;y<85;++y)for(int x=36;x<140;++x)CHECK(g.dot(x,y)==0xe9cd95u); // the first row, under the first window
        g.closed();g.step();g.step();CHECK(g.menu.canvas==page && !g.menu.messages.has(FirstVisit::node));
        // A question with another window over it: when both close, the page comes back without the question.
        const FirstVisit::Window ask{52,68,157,56};
        const auto question=[&](FirstVisit& q){
            q.a.put(FirstVisit::node+0x270,0x16);q.a.put(FirstVisit::node+0x318,2);q.a.put(FirstVisit::node+0x320,0x001c001b);
            q.a.put(FirstVisit::node+0x288,7);q.a.put(FirstVisit::node+0x31c,0);q.a.put(0x021299f0,FirstVisit::node);
        };
        f.window(ask,0x1000,7,0x1000,true);question(f);f.step();
        CHECK(viewer_bazaar::read(f.a.p()).page==FirstVisit::B::question);
        two(f,ask,{30,130,180,40});question(f);
        CHECK(viewer_bazaar::read(f.a.p()).page==FirstVisit::B::question && viewer_bazaar::read(f.a.p()).notices.count==1);
        f.step();f.step();
        f.window(ask,0x100,4,0x400,false);question(f);f.a.put(FirstVisit::node+0x270,0x56);f.a.put(FirstVisit::node+4,0);f.step();
        CHECK(f.menu.visible && f.menu.canvas==page);
    }
    {   // The page never comes empty, and it stays between the recipe list and the materials (8006-8014 no list at all).
        FirstVisit f;f.bars(2);f.recipes(2,0x107);
        f.lower.assign(256*192,0xffa24d38u);f.screen=f.lower;f.step();
        CHECK(f.menu.visible && f.menu.hits.pieces.empty());               // the card opens; its list is on its way in
        for(int y=34;y<173;++y)for(int x=14;x<214;++x)CHECK(f.dot(x,y)==0xe9cd95);
        f.recipes(2);f.step();f.step();CHECK(f.menu.visible);const auto page=f.menu.canvas;
        f.gap(2);f.step();CHECK(f.menu.visible && f.menu.canvas==page && f.menu.hits.pieces.empty());
        f.materials(2);f.step();f.step();CHECK(f.menu.visible && f.menu.canvas!=page && !f.menu.hits.pieces.empty());
        // Back to the shop: the list goes, then the chart and its entries; page and count stay (7574-7590).
        // While the chart goes dark (7575-7587) the card goes up over the shop, with its last page, not a dark one.
        visit(f.a,0xff000200u);f.a.widgets({R2,0,list_item});f.step();CHECK(f.menu.visible && !f.menu.above);
        f.step();const auto left=f.menu.canvas;const auto upper=f.upper;int above=0;
        for(const int k:{14,13,11,10,8,7,5,4,2,1,0,0}){ // as measured, 7575 to 7586; gone at 7587
            for(size_t i=0;i<upper.size();++i){uint32_t c=0;for(int b=0;b<24;b+=8)c|=((upper[i]>>b&255)*uint32_t(k)/16&~3u)<<b;f.upper[i]=0xff000000u|c;}
            f.step();CHECK(f.menu.visible && f.menu.canvas==left && f.menu.above>above && f.menu.above-above<=21 && f.menu.hits.pieces.empty());above=f.menu.above;
        }
        CHECK(above==216);
        for(uint32_t i=0;i<3;++i)f.a.put(visit_record+8+4*i,0xffffffffu);
        f.step();CHECK(!f.menu.visible);
    }
    {   // After a purchase the upper screen goes white (6828-6839). The whole chart whitens with it, evenly and with its
        // words, and the card goes up over the shop; the record is gone with the last of it.
        const std::pair<uint32_t,int> seen[]={{0xfbba41,0},{0xfbbe4d,1},{0xfbc359,2},{0xfbcb71,4},{0xfbcf7d,5},{0xfbd796,7},{0xffdfa2,8},
            {0xffe7b6,10},{0xffebc3,11},{0xfff3db,13},{0xfff7e7,14},{0xfffbf3,15},{0xffffff,16}}; // measured at (175,30)
        for(const auto& s:seen)CHECK(viewer_bazaar::read_whiteness(s.first)==s.second && viewer_bazaar::read_light(s.first)==16);
        for(int k=0;k<16;++k)CHECK(viewer_bazaar::read_whiteness(viewer_bazaar::darkened(0x69cb9a,k))==0 && viewer_bazaar::read_whiteness(viewer_bazaar::darkened(0xfbba41,k))==0); // going dark
        FirstVisit f;f.bars(2);f.materials(2);f.step();f.step();
        f.gap(2);f.step();f.step();CHECK(f.menu.visible && !f.menu.above);
        const auto left=f.menu.canvas;const auto upper=f.upper;int above=0;
        for(const auto& s:seen)if(s.second && s.second<16){
            for(size_t i=0;i<upper.size();++i)f.upper[i]=0xff000000u|viewer_bazaar::whitened(upper[i],s.second);
            f.step();CHECK(f.menu.visible && f.menu.above>above && f.menu.above-above<=21 && f.menu.hits.pieces.empty());above=f.menu.above;
            for(int y=0;y<216;++y)for(int x=0;x<384;++x){
                const bool chart=x>=221 && x<373 && y>=33 && y<174;
                CHECK(f.dot(x,y)==(chart?viewer_bazaar::whitened(left[size_t(y*384+x)],s.second):left[size_t(y*384+x)]));
            }
        }
        CHECK(above>=190);
        for(uint32_t i=0;i<3;++i)f.a.put(visit_record+8+4*i,0xffffffffu);
        f.step();CHECK(!f.menu.visible);
    }
    {   // From the recipes to the materials the parts move with the game's own (tutorial visit, 7993-8027): the values
        // are the ones in memory, the places those on the lower screen, which shows the memory of the picture before.
        FirstVisit f;f.bars(2);f.recipes(2);f.step();f.step();const auto page=f.menu.canvas;
        // The line of a row's mark: the first row under `from` that has the paper's text colour at x 44.
        const auto mark=[&](int x,int from,int to){for(int y=from;y<to;++y)if(f.dot(x,y)==0x573023)return y;return -1;};
        CHECK(mark(44,60,174)==73+8);
        const int out[][3]={{4096,0,0},{4060,0,0},{3956,-2,1},{3784,-5,2},{3545,-11,4},{3248,-20,7},{2896,-30,10},{2490,-43,15},
                            {2046,-57,19},{1567,-73,25},{1056,-89,30},{533,-106,36},{533,-125,42}};
        int last_mark=149+8,last_words=mark(30,175,214);const int words=last_words;
        for(const auto& p:out){
            f.way(1,0x127,uint32_t(p[0]));f.way(2,p[0]>1500?0x107:3,uint32_t(std::max(p[0],1056)));f.page(8+p[1],25,p[2]);f.step();
            // The last row's mark goes up a little each time, never down; the chart does not move.
            int low=-1;for(int y=34;y<174;++y)if(f.dot(44,y)==0x573023)low=y;
            CHECK(f.menu.visible && f.menu.hits.pieces.empty() && low<=last_mark && (low<0?last_mark<60:last_mark-low<=24));last_mark=low;
            const int w=mark(30,175,214);CHECK(w<0 || (w>=last_words && w-last_words<=7));if(w>=0)last_words=w;
            for(int y=33;y<174;++y)for(int x=220;x<374;++x)CHECK(f.dot(x,y)==page[size_t(y*384+x)]);
        }
        CHECK(last_mark<60 && last_words>words+25);
        f.gap(2);f.step();f.step();
        for(int y=34;y<173;++y)for(int x=14;x<214;++x)CHECK(f.dot(x,y)==0xe9cd95); // nothing left behind
        CHECK(f.menu.visible && mark(30,175,214)<0);
        const int in[][4]={{0,300,0,300},{638,167,426,300},{1261,133,848,300},{1858,105,1261,60},{2405,80,1666,50},{2896,57,2046,40},{3312,37,2405,32},
                           {3647,22,2737,25},{3895,10,3043,19},{4046,3,3312,13},{4046,0,3545,9}};
        f.materials(2);last_mark=400;
        for(const auto& p:in){
            f.way(7,0x107,uint32_t(p[0]));f.way(6,0x107,uint32_t(p[2]));f.way(2,0x107,uint32_t(p[0]));
            f.page(25+p[1],12,p[3]);f.step();
            const int m=mark(44,34,174);CHECK(m<0?last_mark==400:m<last_mark);if(m>=0)last_mark=m;
            CHECK(f.menu.visible && f.menu.hits.pieces.empty());
        }
        CHECK(last_mark==69+8);
        f.way(7,7,4046);f.way(6,7,4060);f.way(2,7,3956);f.page(25,12);f.step();f.step();
        FirstVisit g;g.bars(2);g.materials(2);g.step();g.step();
        CHECK(!f.menu.hits.pieces.empty());
        for(int y=31;y<216;++y)for(int x=0;x<384;++x)CHECK(f.dot(x,y)==g.dot(x,y)); // the page as it is without a way in
    }
    {   // No game memory, or a list that cannot be a widget list: nothing is decided (the viewer keeps its colours).
        Reader r;CHECK(!r.read(nullptr).known);
        Image a;a.put(viewer_parts::list_count,widget_max+1);CHECK(!r.read(a.p()).known);
        Image b;b.put(viewer_parts::list_count,1);b.put(viewer_parts::list,0x02200002u);CHECK(!r.read(b.p()).known); // misaligned
        Image c;c.put(viewer_parts::list_count,1);c.put(viewer_parts::list,0x03000000u);CHECK(!r.read(c.p()).known);  // outside RAM
        Image d;d.widgets({});CHECK(r.read(d.p()).known && r.read(d.p()).page==Page::other);                  // empty: other
        // The area map (with its place widget) and the world map (the same module without it).
        Image map;map.widgets({0x020def9cu,0x02136850u,0x02136254u,0x021365d4u,area_map_widget});CHECK(area_map(map.p()));
        Image world;world.widgets({0x020def9cu,0x02136850u,0x02136254u,0x021365d4u});CHECK(!area_map(world.p()));
        CHECK(world_map(world.p()) && !world_map(map.p()) && !world_map(d.p()) && !world_map(nullptr));
        CHECK(!area_map(d.p()) && !area_map(nullptr));
    }
    {   // The Klesta camera cut (New Game, frame 23,623): story intro on the battlefield, scene 0x01090000, no widgets
        // (and the battle root a few frames later, still in the intro): never a page, whatever the colours look like.
        Reader r;Image a;a.scene(0x01090000u);a.widgets({});
        CHECK(r.read(a.p()).known && r.read(a.p()).page==Page::other);
        a.widgets({R0,R1,R2});CHECK(r.read(a.p()).page==Page::other);
        for(const uint32_t s:{0x01040000u,0x01050000u}){a.scene(s);CHECK(r.read(a.p()).page==Page::other);} // loading, pre-battle
        // Klesta, in the game's order: intro 0x09, loading 0x04, a dialogue 0x00 before the battle has begun (the law
        // panel is still being built on top), the objective and law introduction 0x05, then COMMENCE 0x08: the battle's
        // page from COMMENCE on, and its dialogues and turns after that.
        Reader k;Image b;b.widgets({R0,R1,R2,box});
        const std::pair<uint32_t,Page> klesta[]={{0x01090000u,Page::other},{0x01040000u,Page::other},{0x01000000u,Page::other},
            {0x01050000u,Page::other},{0x01080000u,Page::battle},{0x01000000u,Page::battle},{0x01000002u,Page::battle}};
        for(const auto& [s,want]:klesta){b.scene(s);CHECK(k.read(b.p()).page==want);}
        // Leaving the battle module ends it: the next battle starts over.
        b.scene(0x00090000u);b.widgets({0x020def9cu});CHECK(k.read(b.p()).page==Page::other);
        b.scene(0x01000000u);b.widgets({R0,R1,R2});CHECK(k.read(b.p()).page==Page::other);
        // A state loaded in the middle of the turns (turn number in the low half) is a battle at once.
        Reader t;b.scene(0x01000003u);CHECK(t.read(b.p()).page==Page::battle);
    }
    {   // Battle: deployment, privilege menu, dialogue, COMMENCE and turns, with the battle's own widgets first.
        Reader r;Image a;a.widgets({R0,R1,R2,0x020dcfa0u,list_item,unit_roster,list_item});
        for(const uint32_t s:{0x01020000u,0x01060000u,0x01000000u,0x01080000u,0x01000002u}){a.scene(s);CHECK(r.read(a.p()).page==Page::battle);}
        a.put(unit_shown_addr,0x0212b120u);CHECK(r.read(a.p()).page==Page::info); // a unit's page opened from the battle
        a.put(unit_shown_addr,0);CHECK(r.read(a.p()).page==Page::battle);
        Image b;b.scene(0x01000002u);b.widgets({R1,R0,R2});CHECK(r.read(b.p()).page==Page::other); // not the battle's order
    }
    {   // A win (recorded twice): COMPLETE! 0x07, "turns" for ten pictures, Law Bonus 0x0A, "turns" for ten more, then out.
        // The battle's page does not come back in between.
        Reader r;Image b;b.widgets({R0,R1,R2});
        const std::pair<uint32_t,Page> win[]={{0x01080000u,Page::battle},{0x01000002u,Page::battle},{0x01070002u,Page::other},{0x01000002u,Page::other},
            {0x010a0002u,Page::other},{0x01000002u,Page::other},{0x01000002u,Page::other},{0x00000002u,Page::other}};
        for(const auto& [s,want]:win){b.scene(s);CHECK(r.read(b.p()).page==want);}
        b.scene(0x01000002u);CHECK(r.read(b.p()).page==Page::battle); // outside in between: another battle
        // GAME OVER (a defeat, or Return to Title): 0x0F, "turns" again on the black picture, then out.
        for(const auto& [s,want]:{std::pair<uint32_t,Page>{0x010f0002u,Page::other},{0x01000002u,Page::other},{0x00000002u,Page::other},{0x01000002u,Page::battle}}){
            b.scene(s);CHECK(r.read(b.p()).page==want);}
        // Were 0x07 ever to come in the middle of a battle, turns that go on bring the page back; so does COMMENCE.
        b.scene(0x01070002u);CHECK(r.read(b.p()).page==Page::other);
        b.scene(0x01000002u);for(int i=0;i<30;++i)CHECK(r.read(b.p()).page==Page::other);
        CHECK(r.read(b.p()).page==Page::battle && r.read(b.p()).page==Page::battle);
        b.scene(0x01070002u);CHECK(r.read(b.p()).page==Page::other);
        b.scene(0x01000003u);CHECK(r.read(b.p()).page==Page::battle);
        b.scene(0x010a0003u);CHECK(r.read(b.p()).page==Page::other);
        b.scene(0x01080003u);CHECK(r.read(b.p()).page==Page::battle);
        b.scene(0x01000003u);CHECK(r.read(b.p()).page==Page::battle);
    }
    {   // The privilege phase lasts longer than its list. Its confirm box leaves the picker alive.
        Reader r;Image a;a.scene(0x01060000u);
        a.widgets({R0,R1,R2});CHECK(!r.read(a.p()).privilege_menu);
        a.widgets({R0,R1,R2,privilege_owner});CHECK(!r.read(a.p()).privilege_menu);
        auto widgets=a.widgets({R0,R1,R2,privilege_owner,privilege_picker,privilege_header,box});
        const uint32_t owner=widgets[3],header=widgets[5];
        a.put(owner+0x88,header);a.put(header+0x7c,owner);
        a.put(header+0xa0,0x01000000);a.put(owner+0xa0,2u<<16);a.put(owner+0xa4,1);CHECK(!r.read(a.p()).privilege_menu);
        a.put(owner+0xa4,2);CHECK(r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x02000000);CHECK(r.read(a.p()).privilege_menu);
        a.put(owner+0xa4,0);a.put(header+0xa0,0x03000000);CHECK(r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x80000000);CHECK(!r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x02000000);a.put(header+0x7c,0);CHECK(!r.read(a.p()).privilege_menu);
        a.put(header+0x7c,owner);
        a.scene(0x01020000u);CHECK(!r.read(a.p()).privilege_menu);
        a.scene(0x01060000u);a.widgets({R0,R1,R2,privilege_picker});CHECK(!r.read(a.p()).privilege_menu);
    }
    {   // Party Unit Info (scene word 0 on the area map, 0x00090004 in town): roster with its Unit Menu, or with the unit
        // scene while the Unit Menu's slot is empty (Change Jobs handing back); the roster alone is not enough.
        Reader r;Image a;a.widgets({R0,R1,R2,unit_menu,unit_roster,list_item,list_item});CHECK(r.read(a.p()).page==Page::info);
        a.scene(0x00090004u);a.widgets({R0,R1,R2,0,unit_roster,list_item,list_item});CHECK(r.read(a.p()).page==Page::info);
        a.widgets({0x020def9cu,unit_roster});CHECK(r.read(a.p()).page==Page::other);
        // A merchant's Buy / Sell list (item details on the upper screen).
        Image s;s.scene(0x00090002u);s.widgets({0x020def9cu,0x021071acu,shop_list,0x021078a0u,box,list_item});
        CHECK(r.read(s.p()).page==Page::info);
        // The main menu and the area map are not pages of their own.
        Image m;m.widgets({0x020def9cu,0x02136850u,0x02136254u});CHECK(r.read(m.p()).page==Page::other);
    }
    {   // Clan Menu: its widget stays alive under every sub-page (here the Loot page, which uses the loot list).
        Reader r;Image a;a.scene(0x00090002u);
        a.widgets({0x020def9cu,box,box,clan_menu,0x02104da0u});CHECK(r.read(a.p()).page==Page::clan);
        a.widgets({0x020def9cu,box,box,clan_menu,loot_list,0x0210b2c0u,box,0x0210ba24u,loot_owner});CHECK(r.read(a.p()).page==Page::clan);
        // Clan Territory: the Clan Menu closes, the screen fades through black (no widgets, scene 0x00090000), then the
        // area map page (scene 0x00090006, map widgets): still the clan's page.
        a.scene(0x00090000u);a.widgets({0x020def9cu});CHECK(r.read(a.p()).page==Page::other);
        a.scene(map_scene);a.widgets({});CHECK(r.read(a.p()).page==Page::clan);
        a.widgets({0x02133038u,0x0213365cu,0x021330c4u,0x020def9cu,list_item});CHECK(r.read(a.p()).page==Page::clan);
        // The Auction House's Areas page opens the same map page: then it is the auction's.
        Reader q;Image b;b.scene(0x00090002u);b.widgets({0x020def9cu,auction_menu,0x021343f4u});CHECK(q.read(b.p()).page==Page::auction);
        b.scene(map_scene);b.widgets({0x02133038u,0x0213365cu,0x021330c4u,0x020def9cu,list_item});CHECK(q.read(b.p()).page==Page::auction);
        b.scene(0x00090002u);b.widgets({0x020def9cu,auction_records,0x021376b8u,list_item});CHECK(q.read(b.p()).page==Page::auction);
        // The lot preview and bidding (their own cards) are not the house page.
        b.scene(0x00090005u);b.widgets({0x020def9cu,0x021381f0u,0x02138288u});CHECK(q.read(b.p()).page==Page::other);
        // Without knowing which menu opened it (a save state loaded on that page), the map page is not claimed;
        // after another page the owner is forgotten.
        Reader n;CHECK(n.read(b.p()).page==Page::other);
        b.scene(map_scene);b.widgets({0x02133038u});CHECK(n.read(b.p()).page==Page::other);
        Image u;u.widgets({R0,R1,R2,unit_menu,unit_roster});CHECK(q.read(u.p()).page==Page::info);
        CHECK(q.read(b.p()).page==Page::other);
    }
    {   // Bazaar: the loot picker / loot list, or the grade list (a menu list owned by the loot list's kind). The shop's
        // own menu uses the same menu list owned by another kind, and Sell Loot uses other widgets.
        Reader r;Image a;a.scene(0x00090002u);
        a.widgets({0x020def9cu,box,list_item,loot_picker,list_item,loot_list,0x0210b2c0u,0x0210ba24u,loot_owner});
        CHECK(r.read(a.p()).page==Page::bazaar);
        auto objs=a.widgets({0x020def9cu,0x02133c58u,list_item,menu_list,list_item});
        a.put(objs[3]+menu_list_owner,loot_owner);CHECK(r.read(a.p()).page==Page::bazaar);
        a.put(objs[3]+menu_list_owner,0x0213673cu);CHECK(r.read(a.p()).page==Page::other);
        a.widgets({0x020def9cu,0x02135ca8u,0x0213671cu,list_item,0x02136318u});CHECK(r.read(a.p()).page==Page::other);
        // From the loot list to the grade list the game builds the list's box first (~200 frames, box alone): still the
        // Bazaar. The same box alone without a Bazaar list just before it is not.
        Reader g;Image b;b.scene(0x00090002u);
        b.widgets({0x020def9cu,box,list_item,0,list_item,loot_list});CHECK(g.read(b.p()).page==Page::bazaar);
        b.widgets({0x020def9cu,0,list_item,list_box,list_item});CHECK(g.read(b.p()).page==Page::bazaar);
        CHECK(g.read(b.p()).page==Page::bazaar);
        Reader h;CHECK(h.read(b.p()).page==Page::other);
        // The shop's own menu (a menu list owned by another kind) ends it.
        auto menu=b.widgets({0x020def9cu,list_box,list_item,menu_list,list_item});b.put(menu[3]+menu_list_owner,0x0213673cu);
        CHECK(g.read(b.p()).page==Page::other);
        b.widgets({0x020def9cu,0,list_item,list_box,list_item});CHECK(g.read(b.p()).page==Page::other);
    }
    {   // Bazaar, category strip: the pictures come whole, whatever their colours, without the strip behind them.
        std::vector<uint32_t> screen(256u*192u,0x752c24u);
        viewer_bazaar::Canvas out(viewer_clan::width*viewer_clan::height,0x854631u);viewer_clan::Layout hits;
        viewer_bazaar::Painter paint{out,hits,nullptr};
        const uint32_t own[]={0xf7ae24,0xffd79e,0x86340c,0x96451c,0x9e5d34,0xf78e1c,0x0c0000,0x3c7dbe};
        const uint32_t back[]={0x000000,0x0c1028,0x101028,0x823c28,0x753024,0x672d25,0x863c2c};
        const auto at=[&](int x,int y)->uint32_t{return out[static_cast<size_t>((35+y)*viewer_clan::width+147+x)];};
        for(int i=0;i<8;++i)screen[static_cast<size_t>(5*256+190+i)]=own[i];
        for(int i=0;i<7;++i)screen[static_cast<size_t>(6*256+190+i)]=back[i];
        viewer_bazaar::draw_category_pictures(paint,screen.data(),0);
        for(int i=0;i<8;++i)CHECK(at(i,5)==own[i]);
        for(int i=0;i<7;++i)CHECK(at(i,6)==0x854631u);
        CHECK(at(20,12)==0x854631u);
        // A strip that is still dark: nothing, not even its background as a block.
        std::fill(out.begin(),out.end(),0x854631u);std::fill(screen.begin(),screen.end(),0x3a1612u);
        viewer_bazaar::draw_category_pictures(paint,screen.data(),0);
        CHECK(std::all_of(out.begin(),out.end(),[](uint32_t p){return p==0x854631u;}));
    }
    {   // Bazaar, materials: the category's bar comes down in one piece, and nothing of it stands there before it comes.
        constexpr uint32_t strip=0x752c24u,icon=0xf7ae24u,shadow=0x0c0000u,wall=0x0c1028u,empty=0xe9cd95u;
        for(int above=32;above>=0;--above){
            std::vector<uint32_t> screen(256u*192u,0xa24938u);
            for(int y=0;y<26;++y)for(int x=0;x<256;++x){ // the DS bar in rows 0..20, its last one black; the picture's shadow on it
                const int on=y+above;
                screen[static_cast<size_t>(y*256+x)]=on>20?wall:x>=192 && x<=203?on<17?icon:shadow:on==20?0u:strip;
            }
            viewer_bazaar::Canvas out(viewer_clan::width*viewer_clan::height,empty);viewer_clan::Layout hits;
            const viewer_bazaar::Canvas blank=out;
            viewer_bazaar::Painter paint{out,hits,nullptr};
            viewer_bazaar::draw_list(paint,{screen.data(),false,25,{},{},above});
            viewer_bazaar::Slide way;way.words=viewer_bazaar::Slide::in_place-above*128;
            viewer_bazaar::slide_parts(paint,blank,way,false,25);
            const auto at=[&](int x,int y){return out[static_cast<size_t>(y*viewer_clan::width+x)];};
            for(int y=34;y<56;++y){
                const int on=y-34+above;                    // the row of our bar, 22 high, that has come here
                CHECK((at(130,y)==empty)==(on>21) && (at(153,y)==empty)==(on>21));
                if(y>34 && on<=20)CHECK(at(153,y)==(on-1<17?icon:shadow)); // y 34 is above the DS screen's first row
                if(on==21)CHECK(at(153,y)==at(130,y) && at(153,y)==0x653224u); // our edge is whole, no dash on it
            }
        }
    }
    {   // Bazaar, recipes: the letters over the columns keep their colours; the A is as red as the list behind it.
        const uint32_t letters[]={0xef6d3c,0xdfae2c,0x55ae45,0x558e9e,0x7d6d86},back[]={0xa24938,0xa6553c,0x9e4938,0x652c2c,0x8e4534};
        std::vector<uint32_t> screen(256u*192u,0xa24938u);
        for(int i=0;i<5;++i){screen[static_cast<size_t>(20*256+172+i)]=letters[i];screen[static_cast<size_t>(20*256+182+i)]=back[i];}
        viewer_bazaar::Canvas out(viewer_clan::width*viewer_clan::height,0x123456u);viewer_clan::Layout hits;
        viewer_bazaar::Painter paint{out,hits,nullptr};
        viewer_bazaar::draw_list(paint,{screen.data(),true,6});
        for(int i=0;i<5;++i)CHECK(out[static_cast<size_t>(59*viewer_clan::width+145+i)]==letters[i] &&
                                  out[static_cast<size_t>(59*viewer_clan::width+155+i)]==0x123456u);
    }
    {   // Bazaar, materials list: three stars stand free of the scroll bar and of the numbers; the cross has its outline.
        constexpr uint32_t strip=0x752c24u,star=0xffef00u,ink=0xdfd7cfu,bar=0xffae24u,bare=0x123456u;
        constexpr int h=26,first=h+12;
        const auto row=[&](int from,int to){ // where the numbers of this DS place come out
            std::vector<uint32_t> screen(256u*192u,0xa24938u);
            const auto fill=[&](int x0,int x1,int y0,int y1,uint32_t p){for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x)screen[static_cast<size_t>(y*256+x)]=p;};
            fill(0,255,0,20,strip);fill(235,239,9,14,0);fill(236,238,10,12,0xffffefu); // the cross: white in black
            for(int i=0;i<5;++i){fill(204,233,first+16*i+3,first+16*i+12,star);fill(from,to,first+16*i+3,first+16*i+12,ink);}
            fill(238,249,first,first+79,bar);
            viewer_bazaar::Canvas out(viewer_clan::width*viewer_clan::height,bare);viewer_clan::Layout hits;
            viewer_bazaar::Painter paint{out,hits,nullptr};
            viewer_bazaar::draw_list(paint,{screen.data(),false,h});
            return out;
        };
        const auto at=[](const viewer_bazaar::Canvas& c,int x,int y)->uint32_t{return c[static_cast<size_t>(y*viewer_clan::width+x)]&0xffffffu;};
        for(const auto [from,to]:{std::array{183,194},std::array{189,194},std::array{189,200}}){ // two digits to the left or right, and one
            const auto c=row(from,to);
            for(int i=0;i<4;++i){
                const int y=69+18*i+7;
                for(int x=169;x<=198;++x)CHECK(at(c,x,y)==star);
                for(int x=199;x<=202;++x)CHECK(at(c,x,y)==bare);  // as on the DS: four free pixels
                CHECK(at(c,203,y)==bar && at(c,214,y)==bar);
                for(int x=from-36;x<=to-36;++x)CHECK(at(c,x,y)==0x573023u);
                for(int x=to-36+1;x<169;++x)CHECK(at(c,x,y)==bare);
                CHECK(from-36>=142);                              // names end at 141
            }
            for(int y=42;y<=47;++y)CHECK(at(c,192,y)==0);         // the cross: outline, then white
            CHECK(at(c,193,43)==0xffffefu && at(c,191,43)!=0);
        }
        CHECK(viewer_bazaar::rank_x-viewer_bazaar::held_x>=29); // the longest heading of the numbers is 28 wide
    }
    std::puts("dev_window_page_memory: battle / Klesta intro / Unit Info / shop / clan / territory / auction / bazaar PASS");
    return 0;
}
