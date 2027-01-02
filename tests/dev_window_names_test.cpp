// The name label under the turn queue (runtime/dev_window_names.hpp). Authored pictures only: checked blocks
// stand for figures, bars for letters.
#include "dev_window_clan_page.hpp"
#include "dev_window_names.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_names;
using viewer_hud::Tracker;

using Screen=std::vector<uint32_t>;
static void box(Screen& s,int x,int y,int w,int h,uint32_t c){
    for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)if(i>=0 && i<256 && j>=0 && j<192)s[static_cast<size_t>(j*256+i)]=c;
}
static uint32_t coat(int unit){return 0x200010u+static_cast<uint32_t>(unit)*0x0a0713u;} // every unit its own colour
static void figure(Screen& s,int middle,int bottom,int unit,int scale8){
    for(int j=0;j<28*scale8/8;++j)for(int i=0;i<18*scale8/8;++i){
        const int cx=i*8/scale8,cy=j*8/scale8;
        box(s,middle-9*scale8/8+i,bottom-28*scale8/8+1+j,1,1,(cx*7+cy*3)%5<2?coat(unit):((cx+cy)&1?0xf0e0f8u:0x9030b0u));
    }
}
struct Scene {
    int place=1,first=0;              // the ring's place in the turn order; the acting unit's number
    int shift=0,ring_scale=16,many=9;
    int lead=0;                       // how much farther the ring's figure is than the others
    int gone=0;                       // the unit that acted, on its way out: its distance left of the ring (0: none)
    bool tab=true,status=false,foe=false,l=false,r=true;
    bool teal=false; // the page after a broken law
    int foot=0; // 1: the big figure's foot stands between the number's two figures; 2: it also hides their first row
    int level_w=23,job_w=40,status_w=50;
};
constexpr uint32_t cyan=0x79cbd3,cyan_line=0x102051,pink=0xd3aaaa,pink_line=0x592020,orange=0xdb6138,orange_line=0x491008;
static void bubble(Screen& s,int dx,uint32_t fill,uint32_t line,uint32_t shade,int a,int b){
    box(s,130+dx,97,110,1,line);box(s,129+dx,98,112,21,line);box(s,130+dx,98,110,21,fill);
    box(s,130+dx,119,110,1,line);box(s,130+dx,120,110,1,shade);
    box(s,135+dx,99,a,6,0x182028);box(s,137+dx,107,b,10,0x182038);box(s,138+dx,109,b-2,3,0xcbe3db);
}
static Screen page(const Scene& p){
    Screen s(256*192,p.teal?viewer_strip::k_teal:viewer_strip::k_cream);
    for(int y=92;y<192;++y)for(int x=0;x<256;++x)box(s,x,y,1,1,viewer_strip::ground(x,y,p.teal).rgb);
    const int slot[7]={17,47,77,128,179,209,239};
    for(int i=0;i<7;++i){
        const int place=p.place+i-3;
        if(place<1 || place>p.many)continue;
        if(i==3)figure(s,128+p.shift+p.lead,p.ring_scale>8?173:180,p.first+place,p.ring_scale);
        else figure(s,slot[i]+p.shift,180,p.first+place,8);
    }
    if(p.gone>0)figure(s,128-p.gone,178,p.first,10);
    if(p.tab)bubble(s,0,p.foe?pink:cyan,p.foe?pink_line:cyan_line,p.foe?0x792830u:0x184182u,p.level_w,p.job_w);
    if(p.status)bubble(s,-114,orange,orange_line,0x711810,23,p.status_w);
    for(int k=0;k<2;++k)if(k==0?p.l:p.r){
        const int x=k==0?96:144;
        box(s,x,169,16,12,0x101008);box(s,x+1,170,13,8,0xfbfbeb);box(s,x+6,171,2,5,0x101008);
    }
    const int d[2]={p.place/10,p.place%10};
    for(int k=0;k<2;++k){ // a figure per digit: a bar whose holes spell the digit
        box(s,121+8*k,176,6,8,p.teal?viewer_strip::k_teal_number:viewer_strip::k_number); // 8 rows, as in the game
        for(int b=0;b<4;++b)if(d[k]>>b&1)box(s,122+8*k+b,179,1,3,viewer_strip::ground(122+8*k+b,179,p.teal).rgb);
    }
    if(p.foot)box(s,p.foot==1?127:119,176,p.foot==1?2:18,1,0x101008);
    box(s,124,184,8,8,0x10baf3);
    for(int i=1;i<p.place && i<=15;++i)box(s,124-8*i,189,8,3,0x2059c3);
    for(int i=0;i<p.many-p.place;++i)box(s,132+8*i,189,8,3,0xcb4951);
    return s;
}
struct Game {
    std::unique_ptr<Tracker> hud=std::make_unique<Tracker>();std::unique_ptr<Names> names=std::make_unique<Names>();
    Game(){hud->memory.known=true;hud->memory.page=viewer_hud::Page::battle;}
    void show(const Scene& p,int frames=1,bool placing=false){
        const Screen s=page(p);
        for(int i=0;i<frames;++i){hud->update(s.data());names->update(s.data(),*hud,true,placing);}
    }
    bool holds(int slot,int unit) const{ // the unit's own colour is in that queue window
        const viewer_hud::Sprite& q=hud->queue.slot[static_cast<size_t>(slot)];int n=0;
        for(int y=0;y<q.h;++y)for(int x=0;x<q.w;++x)n+=q.get(x,y)==(0xff000000u|coat(unit));
        return n>40;
    }
};
// The label stands, and its words are those of the figure that is the clearer one to see: `before` in the first colour, `now`
// in the second. Its width never jumps and always has room for its words.
static void fits(const Game& g,uint32_t old_fill,int before,uint32_t new_fill,int now,int& wide){
    CHECK(g.names->visible());
    const viewer_hud::Queue& u=g.hud->queue;const bool going=u.count==6 && !u.slot[5].empty();const int left=going?u.slot[5].alpha:0;
    const uint32_t fill=g.names->words().fill;CHECK(fill==old_fill || fill==new_fill);
    if(fill==new_fill)CHECK(g.holds(0,now) && left<=128);
    else CHECK(going?g.holds(5,before) && left>128:g.holds(0,before));
    CHECK(g.names->bubble()>=tab_width(g.names->words()) && (wide==0 || std::abs(g.names->bubble()-wide)<=5));wide=g.names->bubble();
}
static int seen(const Canvas& c,uint32_t rgb){int n=0;for(uint32_t v:c.px)n+=v==rgb;return n;}
static uint32_t px(const Canvas& c,int x,int y){return c.px[static_cast<size_t>(y*viewer_roster::grid_w+x)];}

// Loading a field from Unit Info must show its badges and number together on the first picture.
static void check_loaded_badges(bool has_right_badge) {
    constexpr int settled_frames = 12;
    constexpr int marker_x = 20;
    Game restored, uninterrupted;
    Scene field;
    field.r = has_right_badge;
    uninterrupted.show(field, settled_frames);
    CHECK(uninterrupted.names->visible());
    const auto& expected = uninterrupted.names->draw(marker_x).px;

    Scene previous = field;
    previous.r = !has_right_badge;
    restored.show(previous, settled_frames);
    CHECK(restored.names->draw(marker_x).px != expected);
    const Screen upper = page(previous);
    restored.hud->memory.page = viewer_hud::Page::info;
    for (unsigned i = 0; i <= Tracker::leave_wait; ++i) {
        restored.hud->update(upper.data());
        const bool in_battle = restored.hud->page == viewer_hud::Page::battle;
        restored.names->update(upper.data(), *restored.hud, in_battle, false);
    }
    CHECK(restored.hud->page == viewer_hud::Page::info && restored.hud->battle_open);
    CHECK(restored.names->visible() && restored.holds(0, 1));

    restored.names->align_badges_after_load();
    restored.hud->memory.page = viewer_hud::Page::battle;
    restored.show(field);
    CHECK(restored.holds(0, 1) && restored.holds(1, 2));
    CHECK(restored.names->draw(marker_x).px == expected);

    // Return to the usual menu behaviour immediately. A brief gap keeps R, a new R slides in.
    restored.show(previous);
    const int opening = restored.names->key_r.open;
    if (has_right_badge) {
        CHECK(opening == uninterrupted.names->key_r.open);
    } else {
        CHECK(opening > 0 && opening < viewer_strip::badge_w);
    }
}

static void load_turn(uint64_t frame, const Screen& current, const Screen& previous, unsigned front) {
    Screen buffers(4 * current.size(), 0);
    std::copy(current.begin(), current.end(), buffers.begin() + 2 * front * current.size());
    std::copy(previous.begin(), previous.end(), buffers.begin() + 2 * (1 - front) * current.size());
    auto& pending = video_resume::turn_strip;
    pending.expect(frame);
    pending.read_screens(front, buffers.data(), buffers.size() * sizeof(uint32_t));
}

// The actor can take a step on the very frame being saved. The badge already belongs to that
// frame, but the turn queue waits for a second matching observation before changing the pose.
static void check_pose_change() {
    Scene standing;
    Scene moving = standing;
    moving.lead = 2;
    const Screen before = page(standing);
    const Screen now = page(moving);
    Game reference;
    reference.hud->phase.turns = true;
    for (uint64_t frame = 1; frame <= 3; ++frame) {
        reference.show(frame == 3 ? moving : standing);
        reference.names->record_turn(frame, *reference.hud);
    }
    CHECK(video_resume::turn_strip.settled_frame == 3);
    const auto old_pose = reference.hud->queue.slot[0].px;
    constexpr int marker_x = 20;
    CHECK(reference.names->visible());
    const auto label = reference.names->draw(marker_x).px;
    reference.show(moving);
    const auto new_pose = reference.hud->queue.slot[0].px;
    CHECK(old_pose != new_pose);

    for (unsigned front : {0u, 1u}) {
        for (uint64_t first : {3u, 4u}) {
            Game restored;
            restored.hud->phase.turns = true;
            load_turn(3, now, before, front);
            restored.hud->update(now.data());
            CHECK(restored.names->restore_turn(first, now.data(), *restored.hud));
            restored.names->update(now.data(), *restored.hud, true, false);
            CHECK(restored.hud->queue.slot[0].px == (first == 3 ? old_pose : new_pose));
            CHECK(restored.names->visible() && restored.names->draw(marker_x).px == label);
            restored.show(moving);
            CHECK(restored.hud->queue.slot[0].px == new_pose);
        }
    }
}

static void check_loaded_turn() {
    constexpr uint64_t saved_frame = 12;
    constexpr int marker_x = 20;
    Scene field;
    const Screen upper = page(field);
    Game reference;
    reference.hud->phase.turns = true;
    for (uint64_t frame = 1; frame <= saved_frame; ++frame) {
        reference.show(field);
        reference.names->record_turn(frame, *reference.hud);
        CHECK(video_resume::turn_strip.settled_frame == (frame == 1 ? 0 : frame));
    }
    CHECK(video_resume::turn_strip.settled_frame == saved_frame);
    reference.hud->inspect = true;
    reference.names->record_turn(saved_frame + 1, *reference.hud);
    CHECK(video_resume::turn_strip.settled_frame == 0);
    reference.hud->inspect = false;
    const auto& expected = reference.names->draw(marker_x).px;
    for (bool warm : {false, true}) {
        Game restored;
        restored.hud->phase.turns = true;
        if (warm) {
            Scene earlier = field;
            earlier.lead = 2; // The actor moved within the ring. The next three did not.
            restored.show(earlier, static_cast<int>(saved_frame));
            CHECK(restored.hud->queue.slot[0].px != reference.hud->queue.slot[0].px);
        }
        load_turn(saved_frame, upper, upper, 0);
        restored.names->align_badges_after_load();
        restored.hud->update(upper.data());
        const uint64_t frame = warm ? saved_frame : saved_frame + 1;
        CHECK(restored.names->restore_turn(frame, upper.data(), *restored.hud));
        restored.names->update(upper.data(), *restored.hud, true, false);
        CHECK(restored.hud->queue.count == reference.hud->queue.count);
        for (int i = 0; i < reference.hud->queue.count; ++i) {
            const auto index = static_cast<size_t>(i);
            CHECK(restored.hud->queue.slot[index].px == reference.hud->queue.slot[index].px);
        }
        CHECK(restored.names->draw(marker_x).px == expected);
    }
    Game changed;
    changed.hud->phase.turns = true;
    Scene moving = field;
    moving.lead = 2;
    const Screen next = page(moving);
    load_turn(saved_frame, upper, upper, 0);
    changed.hud->update(next.data());
    CHECK(!changed.names->restore_turn(saved_frame + 1, next.data(), *changed.hud));
    changed.names->update(next.data(), *changed.hud, true, false);
    CHECK(changed.hud->queue.count == 0 && video_resume::turn_strip.upper.empty());
    changed.show(moving);
    CHECK(changed.hud->queue.count > 0);
}

// A matching key may still describe an old pose. A rejected restore must leave the live queue alone.
static void check_restored_queue_pixels() {
    constexpr uint64_t saved_frame = 12;
    Scene field;
    const Screen upper = page(field);
    Game game;
    game.hud->phase.turns = true;
    game.show(field, 2);
    auto& hud = *game.hud;
    CHECK(hud.queue.key == hud.strip && game.holds(0, 1));
    const auto actor = hud.queue.slot[0].px;
    hud.queue.slot[0].px.fill(0);
    const auto version = hud.version;
    auto& pending = video_resume::turn_strip;
    load_turn(saved_frame, upper, upper, 0);
    CHECK(game.names->restore_turn(saved_frame, upper.data(), hud));
    CHECK(hud.version == version + 1 && hud.queue.slot[0].px == actor);
    CHECK(!game.names->restore_turn(saved_frame, upper.data(), hud));

    load_turn(saved_frame, upper, upper, 0);
    CHECK(!game.names->restore_turn(saved_frame + 2, upper.data(), hud));
    CHECK(pending.upper.empty());
    load_turn(saved_frame, upper, upper, 0);
    hud.inspect = true;
    CHECK(!game.names->restore_turn(saved_frame, upper.data(), hud));
    hud.inspect = false;
    CHECK(pending.upper.empty());

    const Screen blank(upper.size(), 0);
    load_turn(saved_frame, blank, blank, 1);
    hud.strip = viewer_hud::strip_key(blank.data());
    const auto key = hud.queue.key;
    CHECK(!game.names->restore_turn(saved_frame, blank.data(), hud));
    CHECK(hud.queue.key == key && hud.version == version + 1 && hud.queue.slot[0].px == actor);
}

// After a broken law the number under the ring is teal. Beside our label it is too, with every figure: those known from
// before the violation (0 and 1), and those seen for the first time after it (3).
static void check_number_colour_after_a_broken_law() {
    constexpr int marker_x = 20;
    constexpr uint32_t cream = viewer_strip::k_number, teal = viewer_strip::k_teal_number;
    Game game;
    Scene scene;
    const auto count = [&](uint32_t colour) { return seen(game.names->draw(marker_x), colour); };
    game.show(scene, 20);
    const int pixels_of_01 = count(cream);
    CHECK(pixels_of_01 > 0 && count(teal) == 0);

    scene.teal = true;
    game.show(scene, 3);
    CHECK(count(cream) == 0 && count(teal) == pixels_of_01);
    scene.place = 3;
    game.show(scene, 14);
    CHECK(game.names->place == 3 && count(cream) == 0 && count(teal) > 0);

    // The next battle has its law again, and all three figures are known.
    game.names->reset();
    scene.teal = false;
    game.show(scene, 20);
    CHECK(game.names->visible() && count(cream) > 0 && count(teal) == 0);
}

// The strip has not rested since the player looked at this unit, so its figure 2 was never learned. The number stands beside
// the label all the same, and does not change when the strip comes to rest.
static void check_number_before_the_strip_rests() {
    constexpr int marker_x = 20;
    Game game;
    Scene scene;
    const auto count_pixels = [&] { return seen(game.names->draw(marker_x), viewer_strip::k_number); };
    game.show(scene, 20);
    scene.place = 2;
    std::vector<int> moving;
    for (scene.shift = 8; scene.shift > 0; scene.shift -= 2) {
        game.show(scene);
        CHECK(game.names->visible() && game.names->place == 2);
        moving.push_back(count_pixels());
    }
    game.show(scene, 10);
    const int pixels_at_rest = count_pixels();
    CHECK(pixels_at_rest > 0);
    for (const int pixels : moving) {
        CHECK(pixels == pixels_at_rest);
    }
}

// Some units stand with a foot in the number's cells for as long as the strip shows them. Nothing is learned from such a
// strip, but the number is there: whole, or without the row that the foot hides on the DS as well.
static void check_number_with_a_foot_in_its_cells() {
    constexpr int marker_x = 20;
    Game game;
    Scene scene;
    const auto count_pixels = [&] { return seen(game.names->draw(marker_x), viewer_strip::k_number); };
    game.show(scene, 20);
    scene.place = 2;
    scene.foot = 1;
    game.show(scene, 20);
    CHECK(game.names->visible() && game.names->place == 2);
    const int whole = count_pixels();
    scene.foot = 2;
    game.show(scene, 20);
    const int without_first_row = count_pixels();
    scene.foot = 0;
    game.show(scene, 20);
    CHECK(whole == count_pixels());
    CHECK(without_first_row > 0);
    CHECK(whole - without_first_row == 6); // the 0 is known by now and whole, the 2 is one row of six pixels short
}

// Place 18 is behind the marks and its 8 was never seen, but 1 and 6 were. The label must not say 16.
static void check_number_behind_the_marks() {
    constexpr int marker_x = 20;
    Game game;
    Scene scene;
    const auto count_pixels = [&] { return seen(game.names->draw(marker_x), viewer_strip::k_number); };
    scene.many = 20;
    for (const int place : {1, 6}) {
        scene.place = place;
        game.show(scene, 20);
    }
    scene.place = 18;
    game.show(scene, 20);
    constexpr int pixels_of_1 = 6 * 8 - 3, pixels_of_8 = 6 * 8 - 3; // one hole each, the 6 has two
    CHECK(game.names->visible());
    CHECK(count_pixels() == pixels_of_1 + pixels_of_8);
}

// A status bubble with the game's own counter, "01/02" for the figures 0, 1, 0 and 2, and the picture of Silence.
static Screen page_with_status_counter(const Scene& scene, const std::array<int, 4>& figures, bool has_picture) {
    constexpr uint32_t dark = 0x182028;
    constexpr uint32_t slash = 0x712818;
    constexpr uint32_t picture_rim = 0x183038;
    constexpr uint32_t white = 0xfbfbeb;
    constexpr std::array<std::array<const char*, 6>, 3> shapes{{
        {"####", "##.#", "##.#", "##.#", "##.#", "####"},
        {"##..", "##..", "##..", "##..", "##..", "##.."},
        {"####", "..##", "####", "##..", "##..", "####"},
    }};
    constexpr std::array<int, 4> first_columns{20, 26, 34, 40};
    Screen screen = page(scene);
    box(screen, 18, 99, 40, 6, orange);
    for (size_t i = 0; i < figures.size(); ++i) {
        for (int row = 0; row < 6; ++row) {
            for (int column = 0; column < 4; ++column) {
                if (shapes[static_cast<size_t>(figures[i])][static_cast<size_t>(row)][column] == '#') {
                    box(screen, first_columns[i] + column, 99 + row, 1, 1, dark);
                }
            }
        }
    }
    for (int row = 0; row < 6; ++row) {
        box(screen, 32 - row / 2, 99 + row, 1, 1, slash);
    }
    if (has_picture) {
        box(screen, 20, 105, 17, 15, orange);
        box(screen, 22, 104, 12, 1, picture_rim);
        box(screen, 20, 106, 16, 11, picture_rim);
        box(screen, 21, 105, 14, 13, white);
    }
    return screen;
}

// Silence has a picture that hides a part of the counter's last row on the DS. Our label shows the counter whole, and the
// picture without the counter's pixels.
static void check_counter_of_a_status_with_a_picture() {
    Game game;
    Scene scene;
    scene.status = true;
    const auto read_label = [&](const std::array<int, 4>& figures, bool has_picture) {
        const Screen screen = page_with_status_counter(scene, figures, has_picture);
        for (int i = 0; i < 20; ++i) {
            game.hud->update(screen.data());
            game.names->update(screen.data(), *game.hud, true, false);
        }
        CHECK(game.names->status.shown && game.names->status.icon.empty() == !has_picture);
        return game.names->status;
    };
    const auto read_whole_counter = [&](const std::array<int, 4>& figures) {
        return viewer_strip::read_tab(page_with_status_counter(scene, figures, false).data(), true).level;
    };

    // The only status: the second "01" shows what the first one lacks.
    const Tab silence = read_label({0, 1, 0, 1}, true);
    CHECK(silence.level == read_whole_counter({0, 1, 0, 1}));
    CHECK(silence.icon.w == 16);
    for (const uint32_t pixel : silence.icon.px) {
        CHECK((pixel & 0xffffffu) != 0x182028u);
    }

    // The first of two: the 1 is known from before.
    CHECK(read_label({0, 1, 0, 2}, true).level == read_whole_counter({0, 1, 0, 2}));

    // Nothing is invented for a figure that was never seen whole, and it is right as soon as it was.
    game.names = std::make_unique<Names>();
    CHECK(!(read_label({0, 2, 0, 1}, true).level == read_whole_counter({0, 2, 0, 1})));
    read_label({0, 2, 0, 2}, false);
    CHECK(read_label({0, 2, 0, 1}, true).level == read_whole_counter({0, 2, 0, 1}));
}

int main(){
    check_pose_change();
    check_counter_of_a_status_with_a_picture();
    check_number_before_the_strip_rests();
    check_number_with_a_foot_in_its_cells();
    check_number_behind_the_marks();
    check_number_colour_after_a_broken_law();
    check_restored_queue_pixels();
    check_loaded_turn();
    check_loaded_badges(true);
    check_loaded_badges(false);
    {   // A law is broken: the page turns teal, name and queue go on, and the next turn is followed there too.
        Game g;Scene p;g.show(p,20);CHECK(g.names->visible() && g.holds(0,1));
        const auto version=g.hud->version;
        p.teal=true;g.show(p,3);
        CHECK(g.names->visible() && g.holds(0,1) && g.holds(1,2) && g.holds(3,4) && g.names->name.fill==cyan);
        {   // the bubble's own colours there: its tail's blends are no part of the unit under it
            Screen s=page(p);
            bubble(s,0,0xb2f3fb,0x181828,0x203041,23,40);box(s,135,99,23,6,0x382841);
            for(int y=121;y<134;++y){const int x=157-y/8+9;box(s,x,y,8,1,0xb2f3fb);box(s,x+8,y,1,1,0x59a2b2);box(s,x-1,y,1,1,0x79cbdb);box(s,x+9,y,2,1,0x181828);}
            const auto r=viewer_strip::read_strip(s.data());
            CHECK(r.ok && r.tab.shown && r.tab.level.w>=20);
            for(const auto& u:r.units)CHECK(u.px.y>=136 || std::abs(u.center-256)<40);
        }
        p.first=1;p.foe=true;p.r=false;p.job_w=33;g.show(p,40);
        CHECK(g.names->visible() && g.names->name.fill==pink && g.holds(0,2) && g.holds(1,3) && g.hud->version>version);
        p.place=12;p.first=0;p.many=16;const Screen s=page(p); // the place in the order: marks and number
        CHECK(viewer_strip::marks_left(s.data())==11 && !viewer_strip::read_strip(s.data()).number.empty());
    }
    {   // The acting unit: its name only together with its figure, the queue as the tracker cuts it.
        Game g;Scene p;
        g.show(p);CHECK(!g.names->visible());
        g.show(p);CHECK(g.names->visible() && g.holds(0,1) && g.holds(1,2) && g.holds(3,4) && g.hud->queue.browse<0);
        const auto r=g.names->cover(1920,1080);
        CHECK(r.x==0 && r.y==label_y*5 && r.h==label_h*5 && r.w>0 && r.w<1920/2);
        // Next turn: while the strip moves the DS shows no name; the new name comes with the new figure.
        p.tab=false;p.r=false;
        for(int i=1;i<=5;++i){p.shift=-10*i;p.ring_scale=16-i;g.show(p);CHECK(!g.names->visible());}
        p=Scene{};p.first=1;p.foe=true;p.r=false;p.shift=0;
        for(int i=0;i<24;++i){g.show(p);CHECK(!g.names->visible() || g.holds(0,2));}
        CHECK(g.names->visible() && g.names->name.fill==pink && g.holds(1,3) && g.holds(3,5));
        // The same when the DS writes the next name at once, before its figure has arrived.
        p.first=2;p.foe=false;p.job_w=33;
        int wide=0;
        for(int i=9;i>0;--i){p.shift=5*i;p.ring_scale=8;g.show(p);fits(g,pink,2,cyan,3,wide);}
        p.shift=0;p.ring_scale=16;for(int i=0;i<24;++i){g.show(p);fits(g,pink,2,cyan,3,wide);}
        CHECK(g.names->visible() && g.holds(0,3));
    }
    {   // A turn ends: the queue slides in the same frames as the strip (recorded: 5 pixels for the next unit and 3 for
        // the others a frame, ten frames; then the ring's figure grows). No figure jumps, the last one comes at the end.
        for(const bool seen:{true,false}){                     // seen: the strip shows the last figure whole at once
            Game g;Scene p;g.show(p,20);CHECK(g.names->visible() && g.hud->queue.count==4);
            Scene q;q.first=1;q.foe=true;q.r=false;q.ring_scale=8;q.job_w=33;
            const viewer_hud::Queue was=g.hud->queue;int wide=g.names->bubble();
            for(int t=1;t<=10;++t){
                q.shift=30-3*t;q.lead=20-2*t;q.many=seen?9:3;q.gone=t<10?14*t:0;q.tab=t!=3 && t!=7;g.show(q); // t 3 and 7: hidden by a big figure
                const viewer_hud::Queue& u=g.hud->queue;
                fits(g,cyan,1,pink,2,wide);CHECK((g.names->words().fill==pink)==(t>=5)); // the DS has the next name from t=1 on
                CHECK(u.count==6 && u.shift==3*t && u.slot[2].px==was.slot[2].px && u.slot[3].px==was.slot[3].px);
                CHECK(g.holds(0,2) && g.holds(1,2) && g.holds(2,3) && g.holds(3,4) && u.slot[2].alpha==255 && u.slot[3].alpha==255);
                CHECK((t==10?u.slot[5].empty():u.slot[5].alpha==255*(10-t)/10 && g.holds(5,1)) && u.slot[0].alpha==(t<10?std::min(254,51*t):255));
                const viewer_hud::Plan at=viewer_hud::plan(1920,1080,*g.hud,false,false);
                CHECK(at.queue && at.place[2].x==at.place[1].x+30*at.mini && at.place[5].y+u.slot[5].ground*at.mini==at.place[0].y+u.slot[0].ground*at.mini);
                CHECK(t==10 && seen?g.holds(4,5) && u.slot[4].alpha==255/6:u.slot[4].empty());
            }
            q.shift=q.lead=q.gone=0;int full=0;
            for(int i=0;i<30;++i){
                if(i==5){q.ring_scale=16;q.many=9;}
                g.show(q);const viewer_hud::Queue& u=g.hud->queue;
                fits(g,cyan,1,pink,2,wide);CHECK(g.holds(0,2) && (u.count==4 || u.shift==30));
                full+=u.count==4;
            }
            CHECK(full>12 && g.names->visible() && g.names->name.fill==pink && g.hud->queue.shift==0 && g.holds(1,3) && g.holds(2,4) && g.holds(3,5));
        }
        // R pressed: the strip moves the same way, but another place is named. That is no turn.
        Game g;Scene p;g.show(p,20);p.place=2;p.l=true;p.ring_scale=8;
        for(int t=1;t<=10;++t){p.shift=30-3*t;p.lead=20-2*t;p.gone=t<10?14*t:0;g.show(p);CHECK(g.hud->queue.count!=6 && g.holds(0,1));}
    }
    {   // The page fades while the queue slides: the slide goes on with what is known, then the queue is the new turn's.
        // When the page is left instead, no slide stays standing.
        for(const bool back:{true,false}){
            Game g;Scene p;g.show(p,20);
            Scene q;q.first=1;q.foe=true;q.r=false;q.ring_scale=8;q.many=3;
            for(int t=1;t<=4;++t){q.shift=30-3*t;q.lead=20-2*t;q.gone=14*t;g.show(q);}
            CHECK(g.hud->queue.count==6 && g.hud->queue.shift==12);
            const auto dark=[&](int light,int frames){
                Screen s=page(q);for(uint32_t& v:s)v=viewer_clan_page::lit(v&0xffffffu,light);
                g.hud->fading=light!=viewer_clan_page::light_full;
                for(int i=0;i<frames;++i){g.hud->update(s.data());g.names->update(s.data(),*g.hud,true,false);}
            };
            for(int light=15;light>=0;--light)dark(light,1);
            CHECK(g.hud->queue.shift==30 && g.hud->queue.slot[5].empty() && g.holds(0,2) && g.holds(2,3) && g.holds(3,4)); // nobody half there
            q.shift=q.lead=q.gone=0;q.ring_scale=16;q.many=9;
            if(back){
                dark(16,20);
                CHECK(g.hud->queue.count==4 && g.hud->queue.shift==0 && g.names->visible() && g.holds(0,2) && g.holds(1,3) && g.holds(3,5));
            }else{
                const Screen s=page(q);g.hud->fading=false;g.names->update(s.data(),*g.hud,false,false);
                CHECK(g.hud->queue.count==3 && g.hud->queue.shift==0 && g.holds(0,2) && g.holds(1,3) && g.holds(2,4));
                for(int k=0;k<3;++k)CHECK(g.hud->queue.slot[static_cast<size_t>(k)].alpha==255);
            }
        }
    }
    {   // Quick Save fades the page to black, each step standing long enough to be read as a page of its own: the
        // name and the figures stay what they were in full light (the window darkens them), and leave with the page.
        for(int place:{1,3}){
            Game g;Scene p;g.show(p,3);
            if(place>1){p.place=place;g.show(p,60);}
            CHECK(g.names->visible());
            const auto queue=g.hud->queue;const auto version=g.hud->version;const auto fill=g.names->name.fill;const bool inspect=g.hud->inspect;
            const auto dark=[&](int light,int frames){
                Screen s=page(p);for(uint32_t& v:s)v=viewer_clan_page::lit(v&0xffffffu,light);
                g.hud->fading=light!=viewer_clan_page::light_full;
                for(int i=0;i<frames;++i){g.hud->update(s.data());g.names->update(s.data(),*g.hud,true,false);}
            };
            const auto same=[&]{
                bool ok=g.names->visible() && g.names->name.fill==fill && g.hud->inspect==inspect && g.hud->version==version && g.hud->queue.count==queue.count;
                for(size_t k=0;ok && k<queue.slot.size();++k)ok=g.hud->queue.slot[k].px==queue.slot[k].px;
                return ok;
            };
            for(int light=15;light>=0;--light){dark(light,3);CHECK(same());}
            dark(0,30);CHECK(same());
            for(int light=1;light<=15;++light){dark(light,3);CHECK(same());}
            dark(16,6);CHECK(g.names->visible() && g.names->name.fill==fill && g.hud->queue.count==queue.count);
            dark(0,3);g.hud->memory.page=viewer_hud::Page::other;
            const Screen black=[&]{Screen s=page(p);for(uint32_t& v:s)v=0;return s;}();
            for(unsigned i=0;i<=Tracker::hold_frames;++i){g.hud->update(black.data());g.names->update(black.data(),*g.hud,g.hud->page==viewer_hud::Page::battle,false);}
            CHECK(g.hud->queue.count==0 && !g.names->visible());
        }
    }
    {   // Unit Info from a battle: game memory names it at once, the DS starts to fade a picture later. Name and queue stay
        // as they were until the page is dark, and stand there again from the first picture of the way back.
        Game g;Scene p;g.show(p,3);CHECK(g.names->visible());
        const auto version=g.hud->version;const auto fill=g.names->name.fill;const int count=g.hud->queue.count;
        const auto frame=[&](int light){
            Screen s=page(p);for(uint32_t& v:s)v=viewer_clan_page::lit(v&0xffffffu,light);
            g.hud->fading=light!=viewer_clan_page::light_full;g.hud->dark=light<=0 || light>=32;g.hud->update(s.data());
            g.names->update(s.data(),*g.hud,g.hud->page==viewer_hud::Page::battle,false);
        };
        const auto stands=[&]{return g.hud->page==viewer_hud::Page::battle && g.names->visible() && g.names->name.fill==fill && g.hud->queue.count==count && g.hud->version==version;};
        g.hud->memory.page=viewer_hud::Page::info;
        frame(16);CHECK(stands());
        for(int light=15;light>0;--light){frame(light);CHECK(stands());}
        frame(0);CHECK(g.hud->page==viewer_hud::Page::info && g.hud->battle_open);
        for(int i=0;i<60;++i){frame(i<16?i:16);CHECK(g.hud->page==viewer_hud::Page::info);}
        frame(0);g.hud->memory.page=viewer_hud::Page::battle;
        for(int light=0;light<16;++light){frame(light);CHECK(stands());}
        for(int i=0;i<6;++i){frame(16);CHECK(g.hud->page==viewer_hud::Page::battle && g.names->visible() && g.names->name.fill==fill && g.hud->queue.count==count);}
        // No fade at all: the page is left after a few pictures, and no word of it stays when the battle is over.
        g.hud->memory.page=viewer_hud::Page::info;
        for(unsigned i=0;i<=Tracker::leave_wait;++i)frame(16);
        CHECK(g.hud->page==viewer_hud::Page::info);
        g.hud->memory.page=viewer_hud::Page::other;
        for(unsigned i=0;i<=Tracker::hold_frames;++i)frame(16);
        CHECK(g.hud->page==viewer_hud::Page::other && !g.names->visible() && g.hud->queue.count==0);
    }
    {   // The battle ends without a fade: the panels go in steps, and a single odd picture never shows.
        Game g;Scene p;g.show(p,3);const Screen s=page(p);
        CHECK(g.hud->own_opacity()==255);
        g.hud->memory.page=viewer_hud::Page::other;int last=255;
        for(int i=0;i<4;++i){g.hud->update(s.data());CHECK(g.hud->own_opacity()==255);}
        for(int i=0;i<8;++i){g.hud->update(s.data());const int now=g.hud->own_opacity();CHECK(now<last && last-now<=32);last=now;}
        CHECK(last==0 && g.hud->page==viewer_hud::Page::battle);
        g.hud->update(s.data());CHECK(g.hud->page==viewer_hud::Page::other && g.hud->own_opacity()==255);
    }
    {   // R: the next unit gets the second marker; the acting unit and the queue stay. Its name shows from the
        // first frame of the scroll, as on the DS, and never goes away on the way.
        Game g;Scene p;g.show(p,3);
        for(int to=2;to<=6;++to){
            int last=-1;
            for(int i=0;i<=12;++i){
                p.place=to;p.l=true;p.shift=i<10?50-5*i:0;p.ring_scale=i<10?8:16;p.job_w=40+to;
                g.show(p);
                CHECK(g.names->visible() && g.names->name.job.w==40+to);
                CHECK(g.hud->queue.browse>=last || to>4);last=g.hud->queue.browse; // moves forward only
                CHECK(g.holds(0,1));
            }
            const int first=std::max(0,to-4);
            CHECK(g.hud->queue.shift==0 && g.hud->queue.count==4);
            for(int k=0;k<3;++k)CHECK(g.holds(1+k,2+first+k));
            CHECK(g.hud->queue.browse==actor_w+small_w/2+small_w*(std::min(to,4)-2)); // under the unit that is named
        }
        // Between the fourth and the fifth place the figures move three pixels a frame, one leaves and one comes in.
        Game q;p=Scene{};q.show(p,3);p.place=4;p.l=true;q.show(p,40);
        p.place=5;
        for(int i=1;i<10;++i){
            q.show(p);
            CHECK(q.hud->queue.shift==3*i && q.hud->queue.count==5);
            // Nobody is cut: the one leaving is gone after two thirds of the way, the one arriving begins after one third.
            CHECK(q.hud->queue.slot[1].alpha==std::max(0,255*(20-3*i)/20) && q.hud->queue.slot[4].alpha==std::max(0,255*(3*i-10)/20));
            for(int k:{0,2,3})CHECK(q.hud->queue.slot[static_cast<size_t>(k)].alpha==255);
            CHECK(q.holds(1,2) && q.holds(4,5));
        }
        q.show(p,2);CHECK(q.hud->queue.shift==0 && q.holds(1,3) && q.holds(3,5));
        // And back to the acting unit: the tracker's own queue again.
        p=Scene{};q.show(p,60);
        CHECK(q.hud->queue.browse<0 && q.hud->queue.shift==0 && q.holds(0,1) && q.holds(1,2) && q.holds(3,4) && q.names->visible());
    }
    {   // A far jump (aiming): nothing of the queue moves before its figures are known.
        Game g;Scene p;g.show(p,3);
        p.place=8;p.l=true;p.tab=false;p.shift=30;p.ring_scale=9;
        for(int i=0;i<5;++i){p.shift-=5;g.show(p);CHECK(!g.names->visible() && g.hud->queue.browse<0 && g.holds(1,2));}
        p.tab=true;p.shift=0;p.ring_scale=16;g.show(p,40);
        CHECK(g.names->visible() && g.holds(0,1) && g.holds(1,6) && g.holds(3,8));
    }
    {   // From a far unit back to the acting one: the queue runs over the figures it knows and is never empty.
        Game g;Scene p;p.many=14;g.show(p,3);
        p.place=11;p.l=true;g.show(p,60);CHECK(g.names->visible() && g.holds(3,11));
        p.place=1;p.l=false;int least=9;
        for(int i=0;i<80;++i){
            g.show(p);least=std::min(least,g.hud->queue.count);
            CHECK(g.hud->queue.browse<0 || g.hud->queue.tone[1]!=0);                                   // the marker has a colour
            if(g.names->visible())CHECK(g.hud->queue.browse<actor_w+small_w/2);                         // and the name waits for it
        }
        CHECK(least>=4 && g.holds(0,1) && g.holds(1,2) && g.holds(3,4) && g.hud->queue.browse<0);
    }
    {   // The way back from a far unit with figures nobody has seen (owner, Dec 22: a figure stood there cut in half):
        // the step begun is finished, then the queue waits on whole places with whole figures.
        Game g;Scene p;p.many=14;g.show(p,3);
        p.place=11;p.l=true;g.show(p,60);
        p.tab=false;p.ring_scale=8;p.shift=22;                 // the strip never stands on its places here: nothing to learn
        for(int at:{9,8,7}){p.place=at;g.show(p,3);}           // 6 and 5 are not known
        g.show(p,20);
        CHECK(g.hud->queue.shift==0 && g.hud->queue.count==4);
        for(int k=0;k<4;++k)CHECK(g.hud->queue.slot[static_cast<size_t>(k)].alpha==255);
        const uint64_t stands=g.hud->queue.key;g.show(p,10);CHECK(g.hud->queue.key==stands);
    }
    {   // A figure that touches its neighbour, or that the DS screen's edge cuts, is shown as it was seen standing free;
        // the picture a status puts above it stays. One never seen free stays as the DS shows it.
        Names n;viewer_hud::Sprite f;f.w=48;f.h=62;f.left=8;f.ground=56;f.ox0=6;f.ox1=41;f.oy0=20;f.whole=true;
        const auto set=[](viewer_hud::Sprite& s,int x,int y,uint32_t v){s.px[static_cast<size_t>(y)*viewer_hud::sprite_max+static_cast<size_t>(x)]=v;};
        for(int y=20;y<56;++y)for(int x=6;x<=41;++x)set(f,x,y,0xff000000u|static_cast<uint32_t>(x*977+y*31));
        viewer_hud::Sprite cut=f;cut.whole=false;cut.ox1=39;
        for(int y=20;y<56;++y)for(int x=39;x<=41;++x)set(cut,x,y,x==39?0xffba3038u:0u);   // the end missing, a neighbour's colour there
        for(int x=20;x<26;++x)set(cut,x,12,0xff123456u);
        viewer_hud::Sprite before=cut;n.mend(before);CHECK(before.px==cut.px);
        n.mend(f);n.mend(cut);
        CHECK(cut.whole && cut.ox1==41 && cut.oy0==12 && cut.get(22,12)==0xff123456u);
        for(int y=20;y<56;++y)for(int x=6;x<=41;++x)CHECK(cut.get(x,y)==f.get(x,y));
        viewer_hud::Sprite another=f;another.whole=false;for(int y=20;y<56;++y)for(int x=6;x<=41;++x)set(another,x,y,0xff00ff00u);
        const auto kept=another.px;n.mend(another);CHECK(another.px==kept);
    }
    {   // The same way back with a strip that stands on its places every other frame, as the game's does: every unit
        // passes in the queue, nobody is left out.
        Game g;Scene p;p.many=14;g.show(p,3);
        p.place=11;p.l=true;g.show(p,60);CHECK(g.names->figures.count(7)==0);
        p.tab=false;p.ring_scale=8;
        for(int at=10;at>=2;--at){p.place=at;p.shift=-25;g.show(p);p.shift=0;g.show(p);}
        for(int at=2;at<=14;++at)CHECK(g.names->figures.count(at)==1);
        p.place=1;p.l=false;p.tab=true;p.ring_scale=16;g.show(p,60);
        CHECK(g.holds(0,1) && g.holds(1,2) && g.holds(3,4) && g.hud->queue.shift==0 && g.hud->queue.browse<0);
    }
    {   // Past the marks' edge (15 before the lit one) the number itself gives the place.
        Game g;Scene p;p.many=30;
        for(int n=1;n<=15;++n){p.place=n;p.l=n>1;g.show(p,14);CHECK(g.names->place==n);}
        for(int n:{16,17,18,17}){p.place=n;g.show(p,14);CHECK(g.names->place==n && g.holds(3,n));}
    }
    {   // The R key comes when the player may look about and goes when the turn ends; L comes with the second place. The
        // bubble and the number move over in steps, and no key lies over the words or the number on the way.
        constexpr uint32_t face=0xfbfbeb;constexpr int whole=13*8-2*5;
        const auto first=[](const Canvas& c,uint32_t rgb,bool last){
            int at=last?-1:viewer_roster::grid_w;
            for(int y=label_y-3;y<label_y+label_h;++y)for(int x=0;x<viewer_roster::grid_w;++x)if(px(c,x,y)==rgb)at=last?std::max(at,x):std::min(at,x);
            return at;
        };
        Game g;Scene p;p.r=false;g.show(p,20);
        const Canvas& c=g.names->draw(20);
        const int number=first(c,viewer_strip::k_number,false),words=seen(c,0x182028),digits=seen(c,viewer_strip::k_number),box=first(c,cyan,false);
        CHECK(g.names->visible() && seen(c,face)==0 && words>0 && digits>0);
        const auto run=[&](int frames,int number_to,int box_to){
            int n=first(g.names->draw(20),viewer_strip::k_number,false),b=first(g.names->draw(20),cyan,false),moving=0;
            for(int i=0;i<frames;++i){
                g.show(p);g.names->draw(20);CHECK(g.names->visible());
                const int now=first(c,viewer_strip::k_number,false),at=first(c,cyan,false);
                CHECK(std::abs((now-at)-(n-b))<=5 && std::abs(at-b)<=5 && seen(c,0x182028)==words && seen(c,0xcbe3db)==38*3);
                if(p.place==1)CHECK(seen(c,viewer_strip::k_number)==digits);
                CHECK(first(c,face,true)<now-1);           // nothing of a key at or behind the number
                moving+=now!=n;n=now;b=at;
            }
            CHECK(n==number_to && b==box_to && moving>=4);
        };
        p.r=true;run(12,number+19,box);CHECK(seen(c,face)==whole);
        // Three frames without it, as between two menus on the DS: nothing moves.
        for(int i=0;i<8;++i){p.r=i>=3;g.show(p);g.names->draw(20);CHECK(seen(c,face)==whole && first(c,viewer_strip::k_number,false)==number+19);}
        p.r=false;run(12,number,box);CHECK(seen(c,face)==0);
        p.place=2;g.show(p,20);
        p.l=true;run(12,number+19,box+19);CHECK(seen(c,face)==whole);
        p.l=false;run(12,number,box);CHECK(seen(c,face)==0);
    }
    {   // The widest names fit, every letter there: level, 81 columns of job, a status, both badges, the number.
        Game g;Scene p;g.show(p,3);p.place=2;p.l=true;p.job_w=81;p.status=true;p.status_w=81;g.show(p,14);
        const Canvas& c=g.names->draw(20);
        CHECK(seen(c,0x182028)==2*23*6 && seen(c,0xcbe3db)==2*79*3 && seen(c,pink)==0 && seen(c,cyan)>0 && seen(c,orange)>0);
        CHECK(seen(c,0xfbfbeb)==2*(13*8-2*5) && seen(c,viewer_strip::k_number)>50);
        CHECK(g.names->label_right()<viewer_roster::grid_w/2);
        for(int y=0;y<viewer_roster::grid_h;++y)for(int x=0;x<viewer_roster::grid_w;++x)
            if(x<label_x || x>=g.names->label_right() || y<label_y-3 || y>=label_y+label_rows)CHECK(px(c,x,y)==viewer_roster::clear);
        // The Judge card opens below it when they would meet, else where it always was.
        viewer_hud::Plan plan;plan.ds=5625;plan.law_home={600,150,500,300};plan.law=plan.law_home;plan.panels[0]=g.names->cover(1920,1080);
        Names::make_room(plan);CHECK(plan.law.y>=(label_y+label_rows)*5 && plan.law_home.y==plan.law.y);
        plan.law_home={1300,150,500,300};plan.law={};Names::make_room(plan);CHECK(plan.law_home.y==150 && plan.law.w==0);
    }
    {   // An open Judge card keeps its place when the label gets shorter, and glides down when a longer one comes to it.
        for(const int ds:{5625,3751,2500,11250}){
            const auto px=[&](int v){return static_cast<int>(int64_t{v}*ds/1000);};
            viewer_hud::CardPlace c;
            const auto plan=[&](bool label){
                viewer_hud::Plan p;p.ds=ds;p.law_home={px(84),px(22),px(222),px(80)};p.law=p.law_home;const int first=p.law_home.y;
                if(label){p.panels[0]={0,px(24),px(90),px(22)};Names::make_room(p);}
                c.hold(p,first);CHECK(p.law.y==p.law_home.y);return p;};
            const int high=plan(false).law_home.y,low=plan(true).law_home.y;CHECK(low>high+px(20));
            const auto frame=[&](unsigned slide,bool label){c.step(slide,plan(label).law_drop);return plan(label).law_home.y;};
            CHECK(frame(0,false)==high && frame(0,true)==low);                          // away: today's places
            for(unsigned k=1;k<=10;++k)CHECK(frame(k,true)==low);                       // opens below the long name
            for(int k=0;k<30;++k)CHECK(frame(10,false)==low);                           // a short name comes: it stays
            for(unsigned k=10;k-->1;)CHECK(frame(k,false)==low);
            CHECK(frame(0,false)==high && frame(1,false)==high && frame(10,false)==high); // the next time it opens there
            int at=high,frames=0;
            for(;at!=low && frames<40;++frames){const int y=frame(10,true);CHECK(y>at && y<=low && y-at<=(low-high)/3+px(1)+2);at=y;}
            CHECK(at==low && frames>=5 && frames<=14);
            for(int k=0;k<5;++k)CHECK(frame(10,true)==low);
        }
    }
    {   // An acting unit with a status: nothing of the orange bubble gets into the queue.
        Game g;Scene p;p.status=true;p.status_w=88;g.show(p,3);
        for(uint32_t v:g.hud->queue.slot[0].px)CHECK((v&0xffffff)!=orange && (v&0xffffff)!=orange_line && (v&0xffffff)!=0x182038);
        CHECK(g.names->status.shown && g.holds(0,1));
    }
    {   // Pixels of a big monster in the lettering's colours, away from the centred name, do not widen the label.
        Game g;Scene p;p.job_w=23;g.show(p,3);const int w=tab_width(g.names->name);
        Screen s=page(p);box(s,146,108,6,4,0xcbe3db);box(s,140,112,3,4,0x182038);
        for(int i=0;i<3;++i){g.hud->update(s.data());g.names->update(s.data(),*g.hud,true,false);}
        CHECK(g.names->visible() && tab_width(g.names->name)==w && g.names->name.job.w==23);
    }
    {   // The place stands beside the label also when the first unit is a monster that hides the figures: known from placing.
        Game g;Scene p;g.show(p,30,true);p.place=2;p.l=true;g.show(p,30,true);p.place=1;p.l=false;
        Screen s=page(p);box(s,118,172,20,10,coat(1));
        for(int i=0;i<4;++i){g.hud->update(s.data());g.names->update(s.data(),*g.hud,true,false);}
        CHECK(g.names->visible() && seen(g.names->draw(20),viewer_strip::k_number)>50);
    }
    {   // While units are placed there is no turn order, also after the badge has gone.
        Game g;Scene p;g.show(p,5,true);CHECK(g.hud->queue.count==0 && !g.names->visible());
        Scene none;none.tab=false;none.many=0;none.r=false;g.show(none,3);CHECK(!g.names->visible() && g.hud->queue.count==0);
    }
    {   // Two figures that swap places on a see-through layer: over any ground the same as fading them one after the other.
        using viewer_hud::faded;using viewer_hud::laid;
        for(const uint32_t ground:{0x000000u,0xffffffu,0x5078c8u})for(int first=0;first<=255;first+=15)for(int second=0;second<=255;second+=15){
            const uint32_t old=0x3080f0u,fresh=0xf0c020u;
            const uint32_t layer=laid(fresh,laid(old,0,first),second);
            const uint32_t seen=faded(layer&0xffffffu,ground,static_cast<int>(layer>>24)),want=faded(fresh,faded(old,ground,first),second);
            for(int k=0;k<24;k+=8)CHECK(std::abs(static_cast<int>((seen>>k)&255u)-static_cast<int>((want>>k)&255u))<=2);
        }
        CHECK(laid(0x123456u,0x80ffffffu,255)==0xff123456u && laid(0x123456u,0,0)==0);
        CHECK(laid(0x123456u,0xff0000ffu,0)==0xff0000ffu); // nothing added: the solid one stays solid
    }
    std::printf("dev_window_names_test: ok\n");
}
