#include "dev_system_config.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_slots.hpp"
#include "dev_system_transition.hpp"
#include "dev_quick_save.hpp"
#include "dev_wide_sheets.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static void check(bool ok,int line){
    if(!ok){std::fprintf(stderr,"System menu check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(expr) check((expr),__LINE__)

// A group of the game's texts in authored memory: message `number` of group 52 has these lines and these two answers.
static uint8_t message_letter(char c) {
    return static_cast<uint8_t>(c == ' ' ? 1 : c >= 'a' ? c - 'a' + 0x1c : c - 'A' + 2);
}
static void put_message(std::vector<uint8_t>& memory, int number, const std::vector<std::string>& lines,
                        const std::vector<std::string>& answers) {
    constexpr uint32_t place = 0x0212e4e8, group = 0x02010000;
    const auto put = [&](uint32_t address, uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            const uint32_t at = address - viewer_shop::ram_base + static_cast<uint32_t>(i);
            memory.at(at) = static_cast<uint8_t>(value >> (8 * i));
        }
    };
    std::vector<uint8_t> text;
    const auto add = [&](const std::string& words) { for (const char c : words) text.push_back(message_letter(c)); };
    for (const std::string& line : lines) {
        add(line);
        text.insert(text.end(), {0xc0, 0});
    }
    text.insert(text.end(), {0xc7, 1});
    for (const std::string& answer : answers) {
        add(answer);
        text.insert(text.end(), {0xc8, 0});
    }
    text.insert(text.end(), {0xc1, 0});

    const uint32_t count = static_cast<uint32_t>(number) + 1, data = 2 + 10 * count;
    put(place + 4, 52000, 2);
    put(place + 0x10, group, 4);
    put(group, count, 2);
    for (uint32_t i = 0; i < count; ++i) {
        put(group + 2 + 10 * i, i + 1 == count ? static_cast<uint32_t>(text.size()) : 0, 4);
        put(group + 6 + 10 * i, data, 4);
    }
    std::copy(text.begin(), text.end(), memory.begin() + (group + data - viewer_shop::ram_base));
}

// French and Spanish: another size of the box, other touch rows, and the game's own words on the card.
static void check_quick_save_languages() {
    using namespace viewer_quick_save;
    constexpr uint32_t manager = 0x02001000, dialog = 0x02002000, table = 0x021312dc;
    constexpr uint32_t first_line = 0x02004000, first_text = 0x02006000, letters = 0x02300000;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    const auto put = [&](uint32_t address, uint32_t value) {
        std::memcpy(memory.data() + address - viewer_shop::ram_base, &value, 4);
    };
    std::memcpy(memory.data() + letters - viewer_shop::ram_base, viewer_shop::charset_head,
                viewer_shop::charset_head_len);

    const std::vector<std::string> message{"ATTENTION", "Bbb bb", "Bb bbbb"}, answers{"Continuer", "Annuler"};
    put_message(memory, message_number, message, answers);
    std::vector<std::string> shown = message;
    shown.insert(shown.end(), answers.begin(), answers.end());
    const auto write_line = [&](uint32_t k, const std::string& words) {
        const uint32_t start = first_text + 64 * k - viewer_shop::ram_base;
        for (uint32_t i = 0; i < 64; ++i) memory[start + i] = i < words.size() ? message_letter(words[i]) : uint8_t{0};
    };
    for (uint32_t k = 0; k < 5; ++k) {
        const uint32_t line = first_line + 0x200 * k;
        put(line, k ? line - 0x200 : 0);
        put(line + 4, k < 4 ? line + 0x200 : 0);
        put(line + 8, k);
        put(line + 0x11c, first_text + 64 * k);
        write_line(k, shown[k]);
    }
    put(0x021299d0, first_line);
    put(0x021299ec, manager);
    put(0x021299f0, dialog);
    put(manager, dialog);
    put(dialog + 0x274, dialog);
    put(dialog + 0x10, 32u << 16 | 30);
    put(dialog + 0x14, 88u << 16 | 196);
    put(dialog + 0x318, 0x10102);
    put(dialog + 0x320, 4u << 16 | 3);
    put(dialog + 0x354, 1u << 16 | 0);
    put(dialog + 0x358, 2);
    put(dialog + 0x270, 0x36);
    put(dialog + 0x1a0, 2);
    put(dialog + 0x1a8, 4096);
    put(dialog + 0x19c, table);
    put(dialog + 0x288, 7);
    for (uint32_t row = 0; row < 2; ++row) {
        const std::array<uint32_t, 5> target{38, 84 + 16 * row, 218, 100 + 16 * row, 1};
        for (uint32_t i = 0; i < 5; ++i) put(table + 20 * row + 4 * i, target[i]);
    }

    CHECK(read(ram, 0).node == dialog);
    write_line(1, "Bbb ba"); // another warning that begins with the same word
    CHECK(!read(ram, 0).node);
    write_line(1, message[1]);
    put(table, 39);
    CHECK(!read(ram, 0).node);
    put(table, 38);

    const Words words = read_words(ram, letters);
    CHECK(words.is_complete() && words.lines == message && words.answers == answers);
    CHECK(!read_words(ram, 0).is_complete());

    viewer_law::Assets assets;
    State state;
    Canvas canvas;
    viewer_clan::Layout hits;
    assets.words.language = dev_game_language::Language::french;
    CHECK(!compose(state, ram, 1, {&assets}, canvas, hits)); // no letters: the game's own box stays
    assets.words.charset = letters;
    CHECK(compose(state, ram, 2, {&assets}, canvas, hits) && state.words.lines == message);
    // The answers of the card reach the touch rows of this box.
    for (int y = 142; y < 178; ++y) {
        const auto p = viewer_clan::touch(hits, 1536, 864, 200 * 4, y * 4);
        const int first = 192 + 84 + (y >= 160 ? 16 : 0);
        CHECK(p.x >= 38 && p.x < 218 && p.y >= first && p.y < first + 16);
    }
    // One line in brown, the rule, then the last two lines.
    const auto at = [&](int x, int y) { return canvas[static_cast<size_t>(y * viewer_clan::width + x)]; };
    CHECK(at(200, 96) == 0xc0965d && at(200, 97) == 0xf3db9e && at(200, 113) != 0xc0965d);
}

static void check_quick_save(){
    using namespace viewer_quick_save;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    auto put=[&](uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)memory.at(address-viewer_shop::ram_base+i)=uint8_t(value>>(8*i));
    };
    constexpr uint32_t manager=0x02001000,dialog=0x02002000,table=0x021312dc;
    // The game's list of text lines, `first` the slot of the first one: four of the message, then the answers.
    constexpr uint32_t lines=0x02004000,words=0x02006000;
    auto write=[&](int k,const char* text){
        for(int i=0;i<64;++i){
            const char c=*text?*text++:0;
            memory.at(words+64*k-viewer_shop::ram_base+i)=uint8_t(!c?0:c==' '?1:c>='a'?c-'a'+0x1c:c-'A'+2);
        }
    };
    auto slots=[&](unsigned first){
        for(unsigned k=0;k<6;++k){
            const auto line=lines+0x200*k;
            put(line,k?line-0x200:0);put(line+4,k<5?line+0x200:0);put(line+8,0xa0000|(first+k));put(line+0x11c,words+64*k);
        }
        put(dialog+0x320,(first+5)<<16|(first+4));put(dialog+0x354,(first+1)<<16|first);
        put(dialog+0x358,(first+3)<<16|(first+2));
    };
    const std::vector<std::string> english{"The Quick Save data will be deleted after it is loaded","If you turn",
                                           "continue from","want to load"};
    put_message(memory,message_number,english,{"Continue","Cancel"});
    for(int k=0;k<4;++k)write(k,english[size_t(k)].c_str());
    write(4,"Continue");write(5,"Cancel");
    CHECK(!viewer_quick_save::read({},0).node);
    put(0x021299ec,manager);put(manager,0x023ffffc);
    CHECK(!viewer_quick_save::read(ram,0).node);
    put(manager,dialog);put(dialog+0x274,dialog);
    put(dialog+0x10,0x200002);put(dialog+0x14,0x6800fb);
    put(dialog+0x318,0x102);slots(0);put(0x021299d0,lines);
    put(dialog+0x270,0x26);put(dialog+0x1a0,1);put(dialog+0x1a8,0x300);
    put(dialog+0x19c,table);
    CHECK(!viewer_quick_save::read(ram,0).node);
    for(unsigned i=0;i<2;++i){
        const auto a=table+20*i;
        put(a,10);put(a+4,100+16*i);put(a+8,245);put(a+12,116+16*i);put(a+16,1);
    }
    // Every opening gets new slots; any other question with the same box is not ours.
    for(unsigned first:{0u,6u,250u}){slots(first);CHECK(viewer_quick_save::read(ram,0).node==dialog);}
    slots(6);put(dialog+0x354,1);CHECK(!viewer_quick_save::read(ram,0).node);
    slots(6);write(0,"The Quick Save data was stored");CHECK(!viewer_quick_save::read(ram,0).node);
    write(0,"The Quick Save data will be deleted after it is loaded");
    CHECK(viewer_quick_save::read(ram,0).node==dialog);
    write(3,"want to save");CHECK(!viewer_quick_save::read(ram,0).node);
    write(3,"want to load");CHECK(viewer_quick_save::read(ram,0).node==dialog);
    put(lines+0x200*5+4,lines);CHECK(!viewer_quick_save::read(ram,0).node); // a broken list
    slots(6);put(lines+0x11c,0x023fffff);CHECK(!viewer_quick_save::read(ram,0).node);
    slots(6);put(0x021299d0,0);CHECK(!viewer_quick_save::read(ram,0).node);
    put(0x021299d0,lines);
    State state;
    Canvas pixels;
    viewer_clan::Layout hits;
    auto step=[&](int frame){return compose(state,ram,frame,{},pixels,hits);};
    CHECK(step(1) && state.last.cancel && hits.pieces.empty());
    put(dialog+0x270,0x36);put(dialog+0x1a0,2);put(dialog+0x1a8,4096);
    put(dialog+0x288,7);put(0x021299f0,dialog);put(dialog+0x318,0x10102);
    CHECK(step(2) && state.last.cancel && state.last.interactive);
    const auto cancel=pixels;
    for(int y=142;y<178;++y)for(int x=40;x<344;++x){
        const auto p=viewer_clan::touch(hits,1536,864,x*4,y*4);
        const int first=192+100+(y>=160?16:0);
        CHECK(p.x>=10 && p.x<245 && p.y>=first && p.y<first+16);
    }
    CHECK(viewer_clan::touch(hits,384,216,41,141).x<0);
    put(dialog+0x318,0x102);
    CHECK(step(3) && !state.last.cancel && cancel!=pixels);
    put(dialog+0x318,0x20102);
    CHECK(!viewer_quick_save::read(ram,dialog).node);
    put(dialog+0x318,0x10102);put(dialog+0x19c,table+4);
    CHECK(!viewer_quick_save::read(ram,dialog).node);
    put(dialog+0x19c,0);put(dialog+0x270,0x76);put(dialog+0x1a0,3);
    put(dialog+0x1a8,0x100);put(0x021299d0,0); // the lines may be gone first
    CHECK(!viewer_quick_save::read(ram,0).node);
    CHECK(step(4) && state.last.cancel && hits.pieces.empty());
    // A retiring dialog may still occupy the list on the last visible frame.
    put(dialog+0x270,0);
    CHECK(step(5) && pixels[108*384+192]==0 && hits.pieces.empty());
    CHECK(!step(6));
    put(manager,0);
    CHECK(!step(7));
}

static void check_name_prompt(){
    namespace sheet=viewer_wide_sheets;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    auto put=[&](uint32_t a,uint32_t n){
        for(unsigned i=0;i<4;++i)memory.at(a-viewer_shop::ram_base+i)=uint8_t(n>>(8*i));
    };
    constexpr uint32_t grid=0x02001000,manager=0x02002000,n=0x02003000,table=0x021312dc;
    sheet::Canvas pixels(256*192),canvas;
    for(int y=0;y<166;++y){
        pixels[y*256+6]=pixels[y*256+249]=0x4f2a1a;
        pixels[y*256+7]=0x3e2616;
    }
    pixels[166*256+6]=pixels[166*256+249]=pixels[167*256+7]=0x3e2616;
    pixels[166*256+7]=0x4f2a1a;
    // Half-lit rails: only the live key grid tells that this is the keyboard.
    CHECK(!sheet::keyboard_rows(pixels.data(),ram));
    put(0x021d51a8,0x003c000a);put(0x021d51bc,grid);
    put(grid+0x90,0x006c00aa);put(grid+0x94,0x00120011);put(grid+0x98,0x000a0006);put(grid+0xa0,60);
    CHECK(sheet::keyboard_rows(pixels.data(),ram)==168);
    put(grid+0xa0,59);CHECK(!sheet::keyboard_rows(pixels.data(),ram));
    put(grid+0xa0,60);
    put(0x021299ec,manager);put(n+0x274,n);put(n+0x318,0x10102);
    sheet::NamePrompt prompt;
    viewer_clan::Layout hits;
    auto draw=[&](){prompt.draw(canvas,{},pixels.data(),168,hits,ram);};
    auto tap=[&](int x,int y){return viewer_clan::touch(hits,768,432,2*x,2*y);};
    for(int w:{106,131}){
        const int x=(256-w)/2;
        put(manager,0);put(0x021299f0,0);
        for(int y=68;y<124;++y)std::fill_n(&pixels[y*256+x],w,0xae4d2c);
        draw();const auto clean=canvas;
        CHECK(tap(310,138).x>=0);
        CHECK(prompt.question==0);
        put(manager,n);put(n+0x10,(68u<<16)+x);put(n+0x14,(56u<<16)+w);
        put(n+0x19c,table);put(n+0x1a0,1);put(n+0x1a8,768);put(n+0x288,0);
        for(unsigned i=0;i<2;++i){
            const auto p=table+20*i;
            put(p,x+8);put(p+4,88+16*i);put(p+8,x+w-8);put(p+12,104+16*i);put(p+16,1);
        }
        draw();CHECK(hits.pieces.empty() && canvas==clean);
        CHECK(prompt.question==n);
        for(int y=69;y<123;++y)std::fill_n(&pixels[y*256+x+1],w-2,0x963c2c);
        pixels[95*256+128]=0xff4d0c;
        draw();CHECK(hits.pieces.empty() && canvas[107*384+192]==0xff4d0c);
        put(0x021299f0,n);put(n+0x1a0,2);put(n+0x1a8,4096);put(n+0x288,7);
        draw();CHECK(hits.pieces.size()==2 && tap(310,138).x<0);
        for(int py=88;py<120;++py)for(int px=x+8;px<x+w-8;++px){
            auto t=tap(px+64,py+12);CHECK(t.x==px && t.y==py+192);
        }
        prompt.reset();canvas.clear();draw();
        CHECK(canvas[107*384+192]==0xff4d0c && hits.pieces.size()==2);
        put(table+4,89);draw();CHECK(hits.pieces.empty());
        put(table+4,88);put(n+0x19c,0);draw();CHECK(hits.pieces.empty());
        put(manager,0);draw();CHECK(tap(310,138).x>=0 && prompt.behind.empty());
        CHECK(prompt.question==0);
    }
}

static void check_sheets(){
    namespace sheet=viewer_wide_sheets;
    using viewer_auction_house::fade;
    using viewer_clan::touch;
    sheet::Canvas src(256*192),canvas;
    viewer_clan::Layout hits;
    auto set=[&](int x,int y,uint32_t v){src[y*256+x]=v;};
    auto s=src.data();
    CHECK(!sheet::records_light(s) && !sheet::keyboard_rows(s));
    set(49,188,0xe79e4d);set(192,188,0xae6534);
    set(57,191,0xd76534);set(194,191,0xe79e4d);
    CHECK(sheet::strip_only(s));
    set(2,8,0x00cc44);
    CHECK(!sheet::strip_only(s));
    std::fill(src.begin(),src.end(),0);
    for(int k=1;k<=16;++k){
        set(105,10,fade(0x4d1c1c,k));
        for(int i=0;i<10;i++){
            set(105,29+i*15,fade(i%2?0x9e3c3c:0x86343c,k));
            set(239,29+i*15,fade(0x241424,k));
        }
        CHECK(sheet::records_light(s)==k);
        set(236,174,fade(0xffcf55,k));
        sheet::records(s,k,{},canvas,hits);
        CHECK(hits.pieces.empty()==(k!=16));
    }
    for(int x=320;x<365;++x){
        auto t=touch(hits,384,216,x,193);
        CHECK(t.x>=224 && t.x<256 && t.y>=192+173 && t.y<384);
    }
    // Back can destroy the table geometry during a fade. Preserve the
    // full-brightness ledger, with no clickable area and no compounded dimming.
    sheet::LedgerExit closing;
    closing.ready(50);
    auto full=canvas;
    sheet::Canvas partial(256*192);
    for(int k=15;k>=1;--k){
        partial[123]=fade(0xffffff,k);
        CHECK(closing.dim(partial.data(),canvas,hits,66-k));
        CHECK(hits.pieces.empty());
        CHECK(canvas[30*384+34]==fade(full[30*384+34],k));
    }
    partial[123]=0;
    CHECK(!closing.dim(partial.data(),canvas,hits,66));
    closing.ready(70);
    partial[123]=0x888888;
    CHECK(!closing.dim(partial.data(),canvas,hits,73));
    closing.ready(74);
    CHECK(closing.dim(partial.data(),canvas,hits,75));
    partial[123]=0xffffff;
    CHECK(!closing.dim(partial.data(),canvas,hits,76));
    set(236,174,0);
    sheet::records(s,16,{},canvas,hits);
    CHECK(hits.pieces.empty());
    for(int i=0;i<3;i++)set(239,29+i*15,0);
    CHECK(!sheet::records_light(s));
    for(int rows:{8,80,168}){
        std::fill(src.begin(),src.end(),0);
        for(int y=0;y<rows-2;y++){
            set(6,y,0x9e5534);set(7,y,0x7d4d2c);set(249,y,0x9e5534);
        }
        set(6,rows-2,0x7d4d2c);set(249,rows-2,0x7d4d2c);
        set(7,rows-2,0x9e5534);set(7,rows-1,0x7d4d2c);
        CHECK(sheet::keyboard_rows(s)==rows);
        sheet::keyboard(canvas,{},s,rows,hits);
        CHECK(hits.pieces.empty()==(rows!=168));
    }
    for(int i=0;i<60;++i)for(int dx:{0,11,22})for(int dy:{0,9,18}){
        int row=i/10,col=i%10;
        auto t=touch(hits,1536,864,4*(24+24*col+dx),4*(69+20*row+dy));
        CHECK(t.x>=16 && (t.x-16)/17==col && t.y>=239 && (t.y-239)/18==row);
    }
    CHECK(touch(hits,384,216,310,103).y>=192+80 && touch(hits,384,216,310,103).y<192+108);
    CHECK(touch(hits,384,216,28,48).x==15);
    CHECK(touch(hits,384,216,245,48).x==174);
    for(int i=0;i<3;i++){
        auto t=touch(hits,384,216,64+i*60,50);
        CHECK(t.x>=35+i*47 && t.x<73+i*47);
    }
    CHECK(touch(hits,384,216,310,138).y>=192+112);
    set(202,119,0x65452c);set(238,119,0x65452c);
    sheet::keyboard(canvas,{},s,168,hits);
    CHECK(touch(hits,384,216,310,138).x<0 && touch(hits,384,216,310,103).x>=0);
    set(202,119,0xae4d2c);set(238,119,0xae4d2c);
    sheet::keyboard(canvas,{},s,168,hits);
    CHECK(touch(hits,384,216,310,138).y>=192+112);
    CHECK(touch(hits,384,216,150,20).x<0);
    set(249,0,0);
    CHECK(!sheet::keyboard_rows(s));
    // The name's cells, the keys and the numbers around the DS centre (columns 127-129): each source
    // pixel reaches the card once and nothing is taken from the neighbour.
    set(249,0,0x9e5534);
    for(int y=168;y<186;++y)for(int x=50;x<194;++x)set(x,y,0xe79e4d);
    for(int i=0;i<9;++i)for(int j=0;j<12;++j)set(57+14*i+j+(57+14*i+j>=128),175,0xdfd7cf);
    set(128,175,0xdfd7cf);
    for(int col=0;col<10;++col){const int x=16+17*col+3;set(x+(x>=128),52,0xdfd7cf);}
    sheet::keyboard(canvas,{},s,168,hits);
    for(int i=0;i<9;++i){
        const int y=18+175-168-2,x=202+17*i;
        CHECK(canvas[y*384+x]!=0xdfd7cf && canvas[y*384+x+1]==0xdfd7cf && canvas[y*384+x+12]==0xdfd7cf);
        CHECK((canvas[y*384+x+13]==0xdfd7cf)==(i==5));
    }
    for(int col=0;col<10;++col)CHECK(canvas[(70+52-48)*384+24+24*col+6]==0xdfd7cf);
    std::fill(src.begin(),src.end(),0);
    for(int y=0;y<192;++y)for(int x=16;x<246;++x)set(x,y,0x86343c);
    for(int i=0;i<10;++i)for(int x=(i%2?127:142);x<=147;x+=5)set(x+(x>=128),29+15*i,0xffffe7);
    sheet::records(s,16,{},canvas,hits);
    for(int i=0;i<10;++i){
        const int x=15+180*(i/5)+20,y=49+26*(i%5)+8;
        CHECK(canvas[y*384+x+(i%2?127:142)]==0x6e291b);
        CHECK(canvas[y*384+x+147+(i%2)]==0x6e291b && canvas[y*384+x+148-(i%2)]!=0x6e291b);
    }
    // The coins of the four token rows: before the words, in Spanish behind the word. Every pixel of the coin comes
    // along, no pixel of the word.
    using dev_game_language::Language;
    for(auto language:{Language::english,Language::french,Language::spanish}){
        const bool behind=language==Language::spanish;
        const int coin=behind?49:20,word=behind?20:36;
        for(int y=0;y<192;++y)for(int x=16;x<246;++x)set(x,y,0x86343c);
        for(int i=5;i<9;++i)for(int dy=-6;dy<=6;++dy){
            for(int x=0;x<14;++x)set(coin+x,29+15*i+dy,0x49badb);
            for(int x=0;x<26;++x)set(word+x,29+15*i+dy,0xdfd7cf);
        }
        viewer_law::Assets assets;assets.words.language=language;
        sheet::records(s,16,{&assets},canvas,hits);
        CHECK(std::count(canvas.begin(),canvas.end(),0x49badbu)==4*14*13);
        CHECK(std::count(canvas.begin(),canvas.end(),0xdfd7cfu)==0);
        for(int j=0;j<4;++j)CHECK(canvas[(57+26*j)*384+195+(behind?39:9)]==0x49badb && canvas[(57+26*j)*384+195+(behind?38:8)]!=0x49badb);
    }
}

// The closing Main Menu stands at the edge of the 16:9 picture; the centre crop has only a part of it.
static void check_main_bridge(){
    namespace transition=viewer_system_transition;
    std::vector<uint32_t> lower(256*192,0),canvas,wide(342*192,0x445566);
    viewer_clan::Layout hits;
    transition::State motion;
    const auto set=[&](int x,int y,uint32_t v){lower[y*256+x]=v;};
    const auto edge_box=[&](int x0,int y0,int w,int h){ // DS columns
        std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
        for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x){
            wide[y*342+x+86]=0x963c2c;
            if(x+43<256)set(x+43,y,0x963c2c);
        }
    };
    const auto present=[&]{return transition::step(motion,transition::Page::none,lower.data(),lower.data(),wide.data(),342,canvas,hits,{},nullptr);};
    for(int y=6;y<68;++y)for(int x=218;x<256;++x)set(x,y,0x963c2c);
    set(216,32,0);set(224,56,0xffffa6);set(226,9,0x551c1c); // System is marked.
    CHECK(present()==transition::Page::none && motion.main_age==0);
    edge_box(184,12,56,46);CHECK(present()==transition::Page::overlay && canvas[40*384+300]==0x445566);
    edge_box(197,24,28,22);CHECK(present()==transition::Page::overlay);
    std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
    CHECK(present()==transition::Page::overlay); // the empty pictures between the two boxes
    for(int y=17;y<48;++y)for(int x=197;x<236;++x)set(x,y,0x963c2c);
    CHECK(present()==transition::Page::overlay && canvas[40*384+260]!=0x445566); // System opens: its own card
    edge_box(100,90,60,38);motion.quick_closing=false;motion.main_age=100;CHECK(present()==transition::Page::none);
    // The held menu is the picture's own menu, pixel for pixel, in the 16:9 picture and in the enlarged one; the map
    // beside it stays live. English (its fixed box) and French (the box from the window).
    for(int scale:{1,2})for(int lang:{0,1}){
        const viewer_clan::Rect box=lang?viewer_clan::Rect{152,4,100,65}:viewer_clan::Rect{172,4,80,65};
        const int w=342*scale;
        std::vector<uint32_t> open(static_cast<size_t>(w)*192*scale);
        for(size_t k=0;k<open.size();++k)open[k]=static_cast<uint32_t>(k*2654435761u)&0xffffffu;
        auto later=open;for(auto& v:later)v^=0x010101;
        const auto shown=later;transition::Canvas menu;transition::State state;if(lang)state.main_box=box;
        transition::hold_main(state,menu,later.data(),w,scale);CHECK(menu.empty() && later==shown); // no menu yet
        state.main_age=0;auto first=open;transition::hold_main(state,menu,first.data(),w,scale);CHECK(first==open);
        state.main_age=1;transition::hold_main(state,menu,later.data(),w,scale);CHECK(later==shown);
        state.main_shown=true;transition::hold_main(state,menu,later.data(),w,scale);
        for(int y=0;y<192;++y)for(int x=0;x<342;++x){
            const bool held=x>=box.x+86 && x<box.x+86+box.w && y>=4 && y<69; // English: columns 258..337
            for(int j=0;j<scale;++j)for(int i=0;i<scale;++i){
                const size_t at=static_cast<size_t>(y*scale+j)*w+x*scale+i;
                CHECK(later[at]==(held?open:shown)[at]);
            }
        }
    }
}
// The Main Menu and System boxes of another language: another width, the same command numbers.
// Titles of our pages in the player's language, from authored text in the game's form.
static void check_page_words(){
    std::vector<uint8_t> memory(4u<<20);
    const auto put=[&](uint32_t a,uint32_t v,int n=4){for(int i=0;i<n;++i)memory[a-0x02000000u+i]=static_cast<uint8_t>(v>>(8*i));};
    const viewer_shop::Ram ram{memory.data()};
    constexpr uint32_t letters=0x02300000u,data=0x02200000u,place=0x0212e4e8u+32*5;
    const std::string list=std::string(viewer_shop::charset_head)+"\xC3\xA9"; // e with an accent is letter 54
    std::memcpy(memory.data()+(letters-0x02000000u),list.data(),list.size());
    constexpr int count=40;
    put(data,count,2);
    uint32_t offset=2+10*count;
    const auto entry=[&](int number,std::vector<int> word){
        word.push_back(0);
        put(data+2+10*number,static_cast<uint32_t>(word.size()));put(data+6+10*number,offset);
        for(int b:word)put(data+offset++,static_cast<uint32_t>(b),1);
    };
    for(int n=0;n<count;++n)entry(n,n==28?std::vector<int>{2,28}:n==29?std::vector<int>{3,29,30}:n==30?std::vector<int>{4}:
                                    n==32?std::vector<int>{5,54}:std::vector<int>{6});
    put(place+4,9000,2);put(place+0x10,data);
    viewer_law::Assets assets;
    struct Titles {std::string system,save,load,config,back;};
    const auto titles=[&]{
        assets.words.update(ram);
        const viewer_clan::DrawData d{&assets};
        return Titles{d.word(viewer_words::system),d.word(viewer_words::save),d.word(viewer_words::load),
                      d.word(viewer_words::config),d.word(viewer_words::back)};
    };
    const uint32_t language=dev_game_language::language_addr;
    CHECK(titles().system=="System" && titles().config=="CONFIG MENU");
    // Words the DS page has only as a picture: ours, by language alone; English in the page's own spelling.
    const auto drawn=[&](viewer_words::Word w,const char* english){return std::string(viewer_clan::DrawData{&assets}.word(w,english));};
    CHECK(drawn(viewer_words::level,"Lv.")=="Lv." && drawn(viewer_words::held,"Held")=="Held" && drawn(viewer_words::hp,"HP")=="HP");
    for(const int l:{2,3,0}){
        put(language,static_cast<uint32_t>(l),1);assets.words.update(ram);
        CHECK(drawn(viewer_words::level,"Lv.")==(l==2?"Nv.":l==3?"Niv.":"Lv."));
        CHECK(drawn(viewer_words::held,"Held")==(l==2?"Tienes":l==3?"STOCK":"Held"));
        CHECK(drawn(viewer_words::hp,"HP")==(l==2?"VT":"HP")); // French has it in its texts: not in this test's group
    }
    put(language,3,1);
    auto t=titles();
    CHECK(t.system=="Aa" && t.save=="Bbc" && t.load=="C" && t.config=="D\xE9");
    CHECK(t.back=="Back"); // the group has no such number: the English word
    put(place+0x10,0);CHECK(titles().save=="Bbc");   // kept while the group is away
    put(language,2,1);CHECK(titles().save=="Save");  // another language: read again
    put(place+0x10,data);CHECK(titles().save=="Bbc");
    put(language,0,1);CHECK(titles().save=="Save");
    // The title's Language menu: the language changes first, the texts follow. Then the words must follow too.
    const uint32_t save_at=data+static_cast<uint32_t>(ram.u32(data+6+10*29));
    put(language,3,1);put(save_at,2,1);CHECK(titles().save=="Abc");
    put(save_at,3,1);CHECK(titles().save=="Bbc");
    // A picture of the button in front of a word is left out.
    const uint32_t load_entry=data+2+10*30,load_at=data+ram.u32(load_entry+4);
    put(load_entry,4);put(load_at,0x04cb,2);put(load_at+2,5,1);put(load_at+3,0,1);CHECK(titles().load=="D");
    // A word with a control code is not used.
    put(language,3,1);put(data+2+10*count,0xc1,1);
    const uint32_t at=data+static_cast<uint32_t>(ram.u32(data+6+10*28));put(at,0xc1,1);
    put(language,0,1);titles();put(language,3,1); // forget the words
    CHECK(titles().system=="System" && titles().save=="Bbc");
}
// A font of empty letters, each 5 pixels wide: enough to see where a word begins.
static viewer_law::Font letters_without_ink(){
    const std::string letters="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    const auto count=static_cast<uint8_t>(letters.size());
    std::vector<uint8_t> image={count,0},widths={count,0};
    for(int i=0;i<count;++i){
        const int place=2+4*count+4*i;
        image.insert(image.end(),{static_cast<uint8_t>(place),static_cast<uint8_t>(place>>8),0,0});
        widths.push_back(5);
    }
    for(int i=0;i<count;++i)image.insert(image.end(),{4,0,0,0}); // a letter without rows
    viewer_law::Font font;
    CHECK(font.set(image.data(),image.size(),reinterpret_cast<const uint8_t*>(letters.data()),letters.size(),
                   widths.data(),widths.size()));
    return font;
}
// The two keys beside the keyboard carry the DS page's word in each language, with the picture of the button before it.
static void check_naming_buttons(){
    constexpr uint32_t ground=0xae4d2c,picture=0x00ff00;
    viewer_wide_sheets::Canvas lower(256*192,ground),canvas;
    for(int y=112;y<128;++y)std::fill_n(&lower[y*256+212],16,picture); // the picture on the "Done" key
    viewer_law::Assets assets;
    assets.font=letters_without_ink();
    const auto left_of_picture=[&](dev_game_language::Language language){
        assets.words.language=language;
        canvas.assign(static_cast<size_t>(viewer_clan::width)*viewer_clan::height,0);
        viewer_clan::Layout hits;
        viewer_wide_sheets::key_action(canvas,{&assets},lower.data(),132,false,hits,0);
        const auto row=canvas.begin()+static_cast<std::ptrdiff_t>(138)*viewer_clan::width;
        return static_cast<int>(std::find(row,row+viewer_clan::width,picture)-row);
    };
    // A longer word begins further to the left, so "Valider" and "Aceptar" stand there instead of "Done".
    const int english=left_of_picture(dev_game_language::Language::english);
    CHECK(left_of_picture(dev_game_language::Language::spanish)<english);
    CHECK(left_of_picture(dev_game_language::Language::french)<english);
}
// The words of the asset file are there in every moment, also where the game has loaded none of its texts.
static void check_words_of_the_file(){
    std::vector<uint8_t> memory(4u<<20);
    const viewer_shop::Ram ram{memory.data()};
    const uint32_t language=dev_game_language::language_addr-0x02000000u;
    const auto word=[](int group,int number,const char* text){
        const char head[4]={static_cast<char>(group),0,static_cast<char>(number),0};
        return std::string(head,4)+text;
    };
    viewer_words::Store words;
    words.spanish_file={word(24,0,"Nada"),word(9,28,"Orden"),word(9,29,std::string(40,'x').c_str()),"ab"};
    words.french_file={word(24,0,"Rien du tout")};
    const auto shown=[&](int now,viewer_words::Word w){
        memory[language]=static_cast<uint8_t>(now);
        words.update(ram);
        return std::string(words[w]);
    };
    using namespace viewer_words;
    CHECK(shown(0,nothing)=="None" && shown(0,delete_letter)=="Delete" && shown(0,done)=="Done");
    CHECK(shown(2,nothing)=="Nada" && shown(2,viewer_words::system)=="Orden");
    CHECK(shown(2,delete_letter)=="Borrar" && shown(2,done)=="Aceptar");
    CHECK(shown(2,save)=="Save"); // longer than the room for a word
    CHECK(shown(3,nothing)=="Rien du tout");
    CHECK(shown(3,viewer_words::system)=="System"); // nothing left of the Spanish ones
    CHECK(shown(3,delete_letter)=="Effacer" && shown(3,done)=="Valider");
    CHECK(shown(0,viewer_words::select)=="Select" && shown(0,was)=="was " && shown(0,ap)=="AP");
    CHECK(shown(2,viewer_words::select)=="Elegir" && shown(2,was)=="antes: " && shown(2,ap).empty());
    CHECK(shown(3,viewer_words::select)=="Choisir" && shown(3,was)=="avant : " && shown(3,ap)=="PA");
    CHECK(shown(0,nothing)=="None" && shown(2,nothing)=="Nada");
}
static void check_menus(){
    namespace menu=viewer_system_menu;
    namespace transition=viewer_system_transition;
    using viewer_clan::touch;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    const auto put=[&](uint32_t a,uint32_t v){for(unsigned i=0;i<4;++i)memory.at(a-viewer_shop::ram_base+i)=uint8_t(v>>(8*i));};
    constexpr uint32_t manager=0x02001000,node=0x02002000;
    const auto window=[&](bool system,int w,uint32_t mode,int row){
        put(0x021299ec,manager);put(manager,node);put(0x021299f0,mode==0x16?node:0);
        put(node+0x10,(4u<<16)|uint32_t(252-w));put(node+0x14,(system?56u<<16:65u<<16)|uint32_t(w));put(node+0x270,mode);
        put(node+0x68c,0x0303u|uint32_t(row)<<16);put(node+0x69c,system?0x23462345:0x10000);put(node+0x6a0,system?0x2348:2);
    };
    CHECK(!menu::commands({}).system && !menu::commands(ram).main);
    window(true,78,0x16,1);
    auto c=menu::commands(ram);
    CHECK(c.system && !c.main && c.open && c.row==1 && c.box.x==174 && c.other_system());
    put(node+0x69c,0x23462344);CHECK(!menu::commands(ram).system);   // Other commands.
    window(true,78,0x16,1);put(node+0x10,(20u<<16)|174);CHECK(!menu::commands(ram).system); // Not in the corner.
    window(true,72,0x16,1);CHECK(menu::commands(ram).system && !menu::commands(ram).other_system());
    window(true,78,0x16,1);
    // The System box itself: 78 wide, the second command chosen.
    std::vector<uint32_t> lower(256*192,0),canvas,wide(342*192,0);
    viewer_clan::Layout hits;
    const auto set=[&](int x,int y,uint32_t v){lower[y*256+x]=v;};
    const auto box=[&](int x0,int y0,int w,int h){
        std::fill(lower.begin(),lower.end(),0);
        for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x)set(x,y,0x963c2c);
    };
    const auto system_box=[&]{
        box(178,7,73,50);
        for(int y=7;y<57;++y)set(176,y,0xef6545);
        for(int row=0;row<3;++row){
            set(184,16+16*row,row==1?0xffffa6:0x331111);
            for(int x=191;x<245;++x)set(x,16+16*row,0xdfd7cf);
        }
    };
    system_box();
    CHECK(menu::matches(lower.data(),c) && !menu::matches(lower.data()) && c.box.x==174);
    menu::compose(lower.data(),{},canvas,hits,c.box);
    const int left=menu::card_left(c.box);
    CHECK(left==239 && menu::card_left({180,4,72,56})==246 && transition::popup_start(canvas,246)==left);
    for(int row=0;row<3;++row){                                       // The whole word, 54 wide, is on the card.
        CHECK(canvas[(38+17*row)*384+left+9+12]==0xdfd7cf && canvas[(38+17*row)*384+left+9+12+53]==0xdfd7cf);
        for(int x:{left+8,300,310,362}){
            const auto t=touch(hits,1536,864,x*4,(38+17*row)*4);
            CHECK(t.x>=178 && t.x<248 && t.y>=192+8+16*row && t.y<192+24+16*row);
        }
    }
    set(184,32,0);CHECK(!menu::matches(lower.data(),c));system_box(); // The picture is not there yet.
    window(true,78,0x06,1);CHECK(!menu::commands(ram).open && menu::matches(lower.data(),menu::commands(ram))); // It begins to close.
    set(247,48,0x112233);CHECK(!menu::matches(lower.data(),c));system_box();
    for(int y=0;y<64;++y)for(int x=255;x>170;--x)set(x,y,lower[y*256+x-1]); // One column to the right.
    CHECK(!menu::matches(lower.data(),c)); // The picture has it exactly where the window's numbers say.
    c=menu::commands(ram);system_box();
    // Main Menu (100 wide), cursor on System: closes, System opens; then the card.
    transition::State motion;
    const auto present=[&](transition::Page p){
        c=menu::commands(ram);
        return transition::step(motion,p,lower.data(),lower.data(),wide.data(),342,canvas,hits,{},nullptr,c);
    };
    window(false,100,0x16,2);
    std::fill(wide.begin(),wide.end(),0x445566);
    box(198,7,58,58);set(204,56,0xffffa6);for(int y=4;y<69;++y){set(196,y,0);set(197,y,0xef6545);}set(207,9,0x551c1c);
    CHECK(present(transition::Page::none)==transition::Page::none && motion.main_age==0);
    // It closes at the edge of the wide picture; the centre crop has only a part of it.
    const auto edge_box=[&](int x0,int y0,int w,int h){
        std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
        for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x){
            wide[y*342+x+86]=0x963c2c;
            if(x+43<256)set(x+43,y,0x963c2c);
        }
    };
    window(false,100,0x06,2);
    CHECK(present(transition::Page::none)==transition::Page::none && motion.main_age==0); // Closing, but still complete.
    edge_box(172,17,60,38);CHECK(present(transition::Page::none)==transition::Page::overlay);
    CHECK(canvas[40*384+300]==0x445566 && transition::popup_start(canvas,transition::corner_left)==transition::corner_left);
    std::fill(wide.begin(),wide.end(),0);
    window(true,78,0x06,0);
    box(186,11,54,40);CHECK(present(transition::Page::none)==transition::Page::overlay);
    CHECK(canvas[40*384+left+10]!=menu::transparent && canvas[40*384+230]==menu::transparent); // The empty System card.
    window(true,78,0x16,1);system_box();
    menu::compose(lower.data(),{},canvas,hits,c.box);
    CHECK(present(transition::Page::menu)==transition::Page::menu && motion.quick_row==1);
    window(true,78,0x06,1);
    box(191,14,46,32);CHECK(present(transition::Page::none)==transition::Page::overlay);
    CHECK(transition::popup_start(canvas,246)>left && canvas[40*384+left]==menu::transparent); // It shrinks with the box.
    // The card opens and closes in the steps of the game's box: the fills measured in English pictures 2013-2017 and
    // 3503-3507 (one column later since the picture is DS-exact), and the same parts of the French and Spanish boxes.
    struct Fill{int w,y,h;};
    const Fill grow[]{{12,27,9},{25,22,19},{36,18,27},{50,13,38},{62,8,47}},shrink[]{{53,11,40},{40,16,30},{29,20,22},{16,26,12},{4,30,3}};
    for(int width_now:{72,78,76})for(bool to_main:{false,true}){
        const viewer_clan::Rect native{252-width_now,4,width_now,56};
        const auto show=[&](Fill f){                          // the game's box with its border; returns that whole box
            f.w=f.w<6?f.w:(f.w+6)*width_now/72-6;
            const int x=native.x+native.w/2-f.w/2,y=f.y;
            std::fill(lower.begin(),lower.end(),0x445566);std::fill(wide.begin(),wide.end(),0x445566);
            for(int j=y-2;j<y+f.h+3;++j)for(int i=x-2;i<x+f.w+4;++i)
                set(i,j,i<x || j<y || i>=x+f.w || j>=y+f.h?0:0x963c2c);
            return viewer_clan::Rect{x-2,y-2,f.w+6,f.h+5};
        };
        const auto extent=[&]{                                // where our card is
            int x0=384,y0=216,x1=-1,y1=-1;
            for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(canvas[y*384+x]!=menu::transparent){
                x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);}
            return viewer_clan::Rect{x0,y0,x1-x0+1,y1-y0+1};
        };
        const auto covers=[&](const viewer_clan::Rect& b){    // nothing of the game's box beside the card (corners are round)
            const auto e=extent();
            return e.x*342<=(b.x+43)*384 && (e.x+e.w)*342>=(b.x+b.w+43)*384 && e.y*192<=b.y*216 && (e.y+e.h)*192>=(b.y+b.h)*216;
        };
        const auto close_to=[&](const viewer_clan::Rect& a,const viewer_clan::Rect& b){
            return std::abs(a.x-b.x)<=16 && std::abs(a.x+a.w-b.x-b.w)<=26 && std::abs(a.y-b.y)<=12 && std::abs(a.y+a.h-b.y-b.h)<=18;
        };
        const viewer_clan::Rect whole{menu::card_left(native),2,371-menu::card_left(native),87};
        motion=transition::State{};
        window(false,width_now==72?80:width_now==78?100:115,0x06,2);
        if(to_main){motion.main_scene.assign(384*216,0x445566);motion.main_age=5;}
        else motion.slot_return_age=10;                       // back from Save or Load
        present(transition::Page::none);
        window(true,width_now,0x06,0);put(node+0x1a0,1);
        const viewer_clan::Rect main_place=motion.main_box.w?motion.main_box:viewer_clan::Rect{172,4,80,65};
        const viewer_clan::Rect on_canvas{(main_place.x+86)*384/342,4,main_place.w*384/342,74};
        auto last=to_main?on_canvas:viewer_clan::Rect{(native.x+native.w/2+43)*384/342,36,1,1};
        for(const auto& f:grow){
            const auto b=show(f);
            CHECK(present(transition::Page::none)==transition::Page::overlay && covers(b));
            const auto e=extent();CHECK(close_to(e,last));last=e;
        }
        CHECK(close_to(last,whole));
        window(true,width_now,0x16,0);put(node+0x1a0,4);
        menu::quick_card({},canvas,menu::card_left(native));
        const auto full=extent();CHECK(full.x==whole.x && full.y==whole.y && full.w==whole.w && full.h==whole.h);
        CHECK(present(transition::Page::menu)==transition::Page::menu);
        last=whole;
        window(true,width_now,0x06,0);put(node+0x830,to_main?2:1);
        for(const auto& f:shrink){
            const auto b=show(f);
            if(f.w==4)put(manager,0);                         // the window is gone one picture before its box
            CHECK(present(transition::Page::none)==transition::Page::overlay && covers(b));
            const auto e=extent();CHECK(close_to(e,last));last=e;
        }
        std::fill(lower.begin(),lower.end(),0x445566);
        CHECK(present(transition::Page::none)==(to_main?transition::Page::overlay:transition::Page::none));
        if(to_main){
            CHECK(close_to(last,on_canvas) && canvas[40*384+300]==0x445566);
            window(false,main_place.w,0x06,2);put(node+0x1a0,1);           // Main is made; four pictures without its box
            for(int k=0;k<4;++k)CHECK(present(transition::Page::none)==transition::Page::overlay && canvas[40*384+300]==0x445566);
            for(int k=1;k<5;++k){
                const int w=12*k,h=10*k;std::fill(wide.begin(),wide.end(),0);
                for(int y=36-h/2;y<36+h/2;++y)for(int x=0;x<w;++x)wide[y*342+86+main_place.x+main_place.w/2-w/2-1+x]=0x963c2c;
                CHECK(present(transition::Page::none)==transition::Page::overlay && canvas[40*384+300]==0x445566);
            }
        }else CHECK(last.w<=24 && last.h<=18);
        put(node+0x830,0);put(node+0x1a0,0);
    }
    {   // Save and Load have pictures without a wide surface: the Main Menu's picture is still there for B afterwards.
        transition::State after;after.main_scene.assign(384*216,0x445566);after.main_box={152,4,100,65};after.last=transition::Page::menu;
        CHECK(transition::step(after,transition::Page::none,lower.data(),lower.data(),nullptr,0,canvas,hits,{},nullptr)==transition::Page::none);
        CHECK(after.last==transition::Page::none && after.main_scene.size()==384*216 && after.main_box.w==100);
    }
    {   // English, the whole way: Main closes, bare map while System is already opening (scale 0), then its box.
        const auto close_main=[&]{
            motion=transition::State{};window(false,80,0x16,2);
            box(218,6,38,62);for(int y=4;y<69;++y)set(216,y,0);set(224,56,0xffffa6);set(226,9,0x551c1c);
            present(transition::Page::none);CHECK(motion.main_age==0);
            std::fill(motion.main_scene.begin(),motion.main_scene.end(),0x445566);
            window(false,80,0x06,2);
            for(int k=0;k<4;++k){edge_box(184+7*k,12+5*k,56-14*k,46-10*k);CHECK(present(transition::Page::none)==transition::Page::overlay);}
            std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
        };
        close_main();
        put(manager,0);CHECK(present(transition::Page::none)==transition::Page::overlay);
        window(true,72,0x06,0);put(node+0x1a0,1);
        for(int k=6;k<=10;++k){CHECK(present(transition::Page::none)==transition::Page::overlay);CHECK(canvas[40*384+300]==0x445566);}
        box(197,17,39,31);CHECK(present(transition::Page::none)==transition::Page::overlay && canvas[40*384+300]!=0x445566);
        // B from System: Main grows again, stands one picture without its title, then the game's own picture is back.
        const auto reopen=[&]{
            window(true,72,0x16,0);motion.last=transition::Page::menu;motion.age=1;motion.main_age=100;motion.main_held=0;
            window(false,80,0x06,2);put(node+0x1a0,1);
            edge_box(184,12,56,46);CHECK(present(transition::Page::none)==transition::Page::overlay);
            std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
            window(false,80,0x16,2);put(node+0x1a0,4);
        };
        reopen();CHECK(present(transition::Page::none)==transition::Page::overlay && canvas[40*384+300]==0x445566);
        box(218,6,38,62);for(int y=4;y<69;++y)set(216,y,0);set(224,56,0xffffa6);set(226,9,0x551c1c);
        CHECK(present(transition::Page::none)==transition::Page::none && motion.main_age==0);
        // Never longer than two pictures, and not when the menu closes again at once.
        reopen();CHECK(present(transition::Page::none)==transition::Page::overlay && present(transition::Page::none)==transition::Page::overlay);
        CHECK(present(transition::Page::none)==transition::Page::none);
        reopen();window(false,80,0x06,2);CHECK(present(transition::Page::none)==transition::Page::none);
        put(node+0x1a0,0);
        // B: no System window comes. The hold ends after 6 pictures as before.
        close_main();put(manager,0);
        CHECK(present(transition::Page::none)==transition::Page::overlay && present(transition::Page::none)==transition::Page::overlay);
        for(int k=0;k<4;++k)CHECK(present(transition::Page::none)==transition::Page::none);
        // B with the cursor on System: the menu's window names its answer (2), so the game's own box is seen shrinking.
        for(bool from_system:{false,true}){
            close_main();motion=transition::State{};
            window(false,80,0x16,2);box(218,6,38,62);for(int y=4;y<69;++y)set(216,y,0);set(224,56,0xffffa6);set(226,9,0x551c1c);
            present(transition::Page::none);CHECK(motion.main_age==0);
            if(from_system){motion.last=transition::Page::menu;motion.age=1;} // and soon after B in the System menu
            window(false,80,0x06,2);put(node+0x830,2);
            for(int k=0;k<4;++k){
                if(k==3)put(manager,0);
                edge_box(184+7*k,12+5*k,56-14*k,46-10*k);CHECK(present(transition::Page::none)==transition::Page::none && !motion.main_shown);}
            std::fill(wide.begin(),wide.end(),0);std::fill(lower.begin(),lower.end(),0);
            CHECK(present(transition::Page::none)==transition::Page::none);put(node+0x830,0);
        }
        reopen();put(node+0x830,2);put(node+0x1a0,1);window(false,80,0x06,2); // an old answer in a new window says nothing
        edge_box(184,12,56,46);motion.age=1;CHECK(present(transition::Page::none)==transition::Page::overlay && motion.main_shown);
        put(node+0x830,0);put(node+0x1a0,0);
        // A System window that never shows its box: the hold ends with the bridge itself (18 pictures).
        close_main();window(true,72,0x06,0);put(node+0x1a0,1);
        for(int k=5;k<=18;++k)CHECK(present(transition::Page::none)==transition::Page::overlay);
        CHECK(present(transition::Page::none)==transition::Page::none);
        put(node+0x1a0,0);
    }
    // A box somewhere else is neither of them.
    motion=transition::State{};window(false,100,0x16,2);
    box(198,7,58,58);set(204,56,0xffffa6);for(int y=4;y<69;++y){set(196,y,0);set(197,y,0xef6545);}set(207,9,0x551c1c);
    present(transition::Page::none);window(false,100,0x06,2);
    edge_box(100,90,60,38);CHECK(present(transition::Page::none)==transition::Page::none);
}
int main(){
    check_name_prompt();
    check_main_bridge();
    check_menus();
    check_naming_buttons();check_words_of_the_file();check_page_words();
    check_sheets();
    check_quick_save();
    check_quick_save_languages();
    using namespace viewer_clan;
    std::vector<uint32_t> lower(256*192,0x963c2c),canvas;
    Layout hits;
    auto set=[&](int x,int y,uint32_t rgb){lower[y*256+x]=rgb;};
    // A window with the same fill as a menu must not take over input.
    CHECK(!viewer_system_menu::matches(lower.data()));
    // Where the values of Config begin, in each language's box.
    struct Settings{Rect box;int label_end,value;};
    for(const Settings& t:{Settings{{31,24,193,81},149,165},Settings{{31,24,193,81},154,170},Settings{{19,24,218,81},129,144}}){
        namespace config=viewer_system_config;
        std::vector<uint32_t> page(256*192,config::ground);
        const auto put=[&](int x,int y,uint32_t v){page[y*256+x]=v;};
        for(int x=t.box.x+16;x<=t.label_end;x+=6)put(x,77,0xdfd7cf);
        put(t.label_end,45,0xdfd7cf);put(t.value-1,93,0x3c1c1c);
        CHECK(config::value_column(page.data(),t.box)==t.value);
    }
    // A synthetic three-row command menu. Its wider hit areas must all lead
    // back inside the corresponding original command (also at laptop scale).
    // DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp).
    set(182,10,0xef6545);set(200,59,0);
    set(198,15,1);set(197,31,2);set(197,49,3);
    CHECK(viewer_system_menu::matches(lower.data()));
    viewer_system_menu::compose(lower.data(),{},canvas,hits);
    for(int row=0;row<3;++row){
        const int y=36+row*17;
        for(int x:{254,301,313,361}){
            const auto at=touch(hits,1616,909,(x*1616+width-1)/width,(y*909+height-1)/height);
            CHECK(at.y==192+14+row*16 && at.x>=184 && at.x<240);
        }
    }
    CHECK(touch(hits,width,height,290,12).x<0);
    CHECK(canvas[width+244]==viewer_system_menu::transparent);
    set(200,59,0x121212);
    CHECK(!viewer_system_menu::matches(lower.data()));
}
