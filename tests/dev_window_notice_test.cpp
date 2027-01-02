// Authored text and numbers only; no window, font file or game input.
// Checks the message box both viewers draw and the letters the SDL viewer
// draws itself (dev_window_notice.hpp).
#include "dev_window_notice.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"notice check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_notice;

static void check_box(){
    CHECK(duration_ms(11)==2500 && duration_ms(55)==2500 && duration_ms(200)==9000);
    CHECK(letter_size(959)==39 && letter_size(1080)==45 && letter_size(200)==14);
    CHECK(text_room(1920,45)==1740 && text_room(10,14)==1);
    // Centred, one letter size below the top edge, one letter size of paper at each side.
    const Rect at=box({0,60,1920,1080},45,300,60);
    CHECK(at.x==765 && at.y==105 && at.w==390 && at.h==105);
    // Never wider than the view.
    CHECK(box({0,0,320,180},14,900,19).w==312);
}
// The incoming layout ID alone must not move a notice over a different panel.
static void check_live_slots() {
    struct Equipment {
        enum class Page { slots, inventory };
        int hits = 0;
        int slots_card = 1;
        int drawn = slots_card;
        int layout_id() const { return drawn; }
        Page seen = Page::slots;
        bool question_held = false;
        bool leaving = false;
    };
    struct Window {
        Equipment party_equipment;
        bool clan_layer = false;
    } window;
    auto& equipment = window.party_equipment;
    struct Card { const int* hits; } card{&equipment.hits};
    CHECK(is_equipment_slots(window, card));
    card.hits = nullptr;
    CHECK(!is_equipment_slots(window, card));
    card.hits = &equipment.hits;
    equipment.drawn = 0;
    CHECK(!is_equipment_slots(window, card));
    equipment.drawn = equipment.slots_card;
    equipment.seen = Equipment::Page::inventory;
    CHECK(!is_equipment_slots(window, card));
    equipment.seen = Equipment::Page::slots;
    equipment.question_held = true;
    CHECK(!is_equipment_slots(window, card));
    equipment.question_held = false;
    equipment.leaving = true;
    CHECK(!is_equipment_slots(window, card));
    equipment.leaving = false;
    window.clan_layer = true;
    CHECK(!is_equipment_slots(window, card));
}

// Only a complete, framed success notice can use the space beside Help and below Back.
static void check_slot_notices() {
    const Rect view{11, 23, 768, 432};
    const int size = letter_size(view.h);
    const Rect exact{view.x + 510, view.y + 388, 250, 42};
    CHECK(notice_box(view, size, 214, 24, true, "State loaded") == exact);
    CHECK(notice_box(view, size, 214, 24, true, L"State saved") == exact);
    CHECK(notice_box(view, size, 215, 24, true, "State saved") == box(view, size, 215, 24));
    CHECK(notice_box(view, size, 214, 25, true, L"State loaded") == box(view, size, 214, 25));
    const Rect normal = box(view, size, 214, 24);
    CHECK(notice_box(view, size, 214, 24, false, "State loaded") == normal);
    CHECK(notice_box(view, size, 214, 24, true, L"Could not load") == normal);
    CHECK(notice_box(view, size, 214, 24, true, "State saved elsewhere") == normal);

    const Rect fractional{31, 19, 1366, 768};
    const int letters = letter_size(fractional.h);
    const auto words = text("State loaded", letters, text_room(fractional.w, letters));
    const Rect at = notice_box(fractional, letters, words.w, words.h(), true, "State loaded");
    CHECK((at.x - 2 - fractional.x) * 384 >= 254 * fractional.w);
    CHECK((at.x + at.w + 2 - fractional.x) * 384 <= 381 * fractional.w);
    CHECK((at.y - 2 - fractional.y) * 216 >= 193 * fractional.h);
    CHECK(at.y + at.h + 2 <= fractional.y + fractional.h);
}

static void check_wrap(){
    CHECK(width("State saved",1)==width("State",1)+width("saved",1)+1+advance(' ',1));
    CHECK(width("",3)==0 && width("i",3)==3);
    auto lines=wrap("one two  three",1,width("one two",1));
    CHECK(lines.size()==2 && lines[0]=="one two" && lines[1]=="three");
    lines=wrap("first\n\nthird",2,1000);
    CHECK(lines.size()==3 && lines[0]=="first" && lines[1].empty() && lines[2]=="third");
    // A folder name longer than the line is cut, and nothing of it is lost.
    const std::string path="/demo/player/.local/share/project-ivalice/saves/backups";
    lines=wrap("In:\n"+path,2,120);std::string joined;
    for(size_t i=1;i<lines.size();++i){CHECK(width(lines[i],2)<=120);joined+=lines[i];}
    CHECK(lines[0]=="In:" && lines.size()>2 && joined==path);
    // Every line fits for every width, and the words stay in order.
    const std::string words="Your last session didn't close normally. The save it made was kept (the older one is in backups).";
    for(int room=60;room<900;room+=7){
        std::string all;
        for(const auto& line:wrap(words,2,room)){CHECK(width(line,2)<=room);all+=(all.empty()?"":" ")+line;}
        CHECK(room<140 || all==words);
    }
    CHECK(wrap("x",1,1).size()==1 && wrap("",1,50).size()==1);
    // Letters outside plain ASCII: one mark each, never half a letter.
    CHECK(plain("Spi\xc3\xa9le \xe2\x82\xac\t!")=="Spi?le ? !");
    // Every plain ASCII sign the messages use has its own picture.
    for(const char c:std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 +-.,'\"()/:!&_\\~[]=%;#*@$<>"))
        CHECK(glyph(c) && glyph(c)->c==c);
}
static void check_letters(){
    // Same line distance as Segoe UI at this letter size, letters enlarged by a whole number.
    const Text t=text("State saved",39,2000);
    CHECK(t.lines.size()==1 && t.scale==4 && t.line_h==52 && t.h()==52 && t.w==width("State saved",4));
    // Drawn pieces: inside the text's own box, and together exactly the ink of the letters.
    int ink=0,want=0,left=1<<20,right=0,top=1<<20,bottom=0;
    t.draw(t.w,true,[&](int x,int y,int w,int h){
        ink+=w*h;left=std::min(left,x);right=std::max(right,x+w);top=std::min(top,y);bottom=std::max(bottom,y+h);
    });
    for(const char c:std::string("State saved"))for(const char* row:glyph(c)->row)for(;row && *row;++row)want+=*row=='#'?16:0;
    CHECK(ink==want && left>=0 && right<=t.w && top==12 && bottom==40);
    // Centred: as much room left as right (one pixel of rounding).
    int from=1<<20;t.draw(t.w+100,true,[&](int x,int,int,int){from=std::min(from,x);});CHECK(from==left+50);
    from=1<<20;t.draw(t.w+100,false,[&](int x,int,int,int){from=std::min(from,x);});CHECK(from==left);
}
static void check_quit(){
    // Middle of the view, text above the bar, the bar inside the box at every progress.
    for(const Rect view:{Rect{0,44,610,915},Rect{0,60,1920,1080},Rect{202,0,1212,909}})for(const double progress:{0.0,0.5,1.0}){
        const int size=quit_letter_size(view.h);const QuitBox q=quit_box(view,size,24*size/2,size*4/3,progress);
        CHECK(std::abs((q.box.x*2+q.box.w)-(view.x*2+view.w))<=1 && std::abs((q.box.y*2+q.box.h)-(view.y*2+view.h))<=1);
        CHECK(q.text.y==q.box.y+size/2 && q.text.y+q.text.h<=q.track.y && q.track.y+q.track.h+size/2==q.box.y+q.box.h);
        CHECK(q.track.x==q.box.x+size && q.track.w==q.box.w-2*size && q.done.w==static_cast<int>(q.track.w*progress));
    }
}
static void check_one_line(){
    const std::string words="Keep holding Esc to quit";
    const Text wide=one_line(words,49,1800),same=text(words,49,1800);
    CHECK(wide.lines.size()==1 && wide.scale==same.scale && wide.line_h==same.line_h);
    // The Standard window at 610 wide has room for the full size; a narrower one gets smaller letters in the same height.
    CHECK(one_line(words,41,610-8-2*41).lines.size()==1 && one_line(words,41,610-8-2*41).scale==text(words,41,1800).scale);
    const Text narrow=one_line(words,41,400);
    CHECK(narrow.lines.size()==1 && narrow.w<=400 && narrow.scale<text(words,41,1800).scale && narrow.line_h==text(words,41,1800).line_h);
    CHECK(one_line(words,14,60).scale==1); // never smaller than the font itself
}
static void check_stacked(){
    // The Windows words, unchanged; only the three gamepad names differ.
    CHECK(key_help(playstation_names)=="Arrows: Move   Z/A: Confirm   X/B: Back   Enter: Start   Shift: Select\n"
                                       "Q/W: L/R   Hold Esc: Quit   Pad: Cross Confirm, Circle Back, Options Start");
    CHECK(key_help(xbox_names).find("Pad: A Confirm, B Back, Menu Start")!=std::string::npos);
    CHECK(key_help(plus_button_names).find("Pad: A Confirm, B Back, + Start")!=std::string::npos);
    CHECK(band_scale(800)==1 && band_scale(1200)==2 && band_scale(2160)==3);
    // Both screens at one even scale, centred.
    Rect at=stacked_display(512,768,0);CHECK(at.x==0 && at.y==0 && at.w==512 && at.h==768);
    at=stacked_display(610,959,44);CHECK(at.w==610 && at.h==915 && at.x==0 && at.y==44);
    at=stacked_display(1920,1200,0);CHECK(at.w==800 && at.h==1200 && at.x==560 && at.y==0);
    at=stacked_display(100,20,44);CHECK(at.w==0 && at.h==0);
}
// Help > About said 0.2.0 up to v0.4.6: the window had a version of its own that nobody updated.
static void check_about(){
    const int numbers[]={IVALICE_VERSION_NUMBERS};
    const std::string version=std::to_string(numbers[0])+"."+std::to_string(numbers[1])+"."+std::to_string(numbers[2]);
    CHECK(version==IVALICE_VERSION_TEXT);
    CHECK(about_text().starts_with("Project Ivalice "+version+" (playtest)\n"));
}
int main(){
    check_live_slots();
    check_slot_notices();
    check_about();check_box();check_wrap();check_letters();check_stacked();check_quit();check_one_line();
    std::puts("dev_window_notice: PASS");
}
