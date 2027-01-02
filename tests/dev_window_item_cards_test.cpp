#include "dev_page_under_help.hpp"
#include "dev_item_cards.hpp"
#include "open_parts_fixture.hpp"
#include "outlined_letters_fixture.hpp"
#include "dev_party_equipment_view.hpp"
#include "dev_optimize_resume.hpp"
#include "dev_selected_unit_state.hpp"
#include "kind_bar_picture.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static void check(bool result,int line){
    if(!result){std::fprintf(stderr,"Item List check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(result) check((result),__LINE__)
using namespace viewer_item_cards;
// The Unit Menu's own record of its pages, as the game keeps it: a fixed place for each page's widget, a row of six for
// the button lines, whatever the order in the list of open widgets (dev_unit_pages.hpp).
static void link_menu(std::vector<uint8_t>& ram){
    namespace pages=viewer_unit_pages;
    constexpr uint32_t record=0x02050000;
    auto put=[&](uint32_t a,uint32_t v){std::memcpy(ram.data()+a-viewer_shop::ram_base,&v,4);};
    const viewer_shop::Ram r{ram.data()};
    auto object=[&](uint32_t i){return r.u32(viewer_parts::list+4*i);};
    for(uint32_t at=0;at<0xd0;at+=4)put(record+at,0);
    put(object(3)+0x7c,record);put(record+0xc4,object(3));
    uint32_t line=0;
    for(uint32_t i=5;i<viewer_parts::places && object(i);++i){
        const auto type=r.u32(object(i));
        if(type==pages::button_line){
            // As recorded: the page's line, the one at the right, the one beside the page's, L and R. The one behind the
            // list of items is the upper screen's, with slots before it or without.
            constexpr uint32_t row[]={0,2,1,3,4,5};
            if(r.u32(object(i-1))==0x02139d68)line=3;
            put(object(2)+pages::first_line+4*row[line++],object(i));continue;
        }
        for(int p=0;p<pages::part_count;++p){
            if(type!=pages::places[p].type || r.u32(record+pages::places[p].at))continue;
            if(p==pages::gear_slots && r.u16(r.u32(object(i)+8)+0x9c)==4)continue; // the four of Set Abilities
            put(record+pages::places[p].at,object(i));break;
        }
    }
}
// The answers are the same wherever a page's part stands in the game's list. Only the menu's own five have fixed places.
static void check_any_place(std::vector<uint8_t> ram, Owner expected_owner) {
    namespace pages = viewer_unit_pages;
    const viewer_shop::Ram memory{ram.data()};
    const auto write_word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
    };
    constexpr uint32_t far_place = 25;
    const auto before = pages::read(memory);
    CHECK(before.ok && !before.strange);

    for (uint32_t place = pages::menu.size(); place < far_place; ++place) {
        const uint32_t object = memory.u32(viewer_parts::list + 4 * place);
        if (!object) continue;

        move_open_part(write_word, object, place, far_place);
        const auto moved = pages::read(memory);
        CHECK(moved.ok && !moved.strange);
        CHECK(moved.part == before.part && moved.state == before.state && moved.line == before.line);
        CHECK(menu_owner(ram.data()) == expected_owner);
        move_open_part(write_word, object, far_place, place);
    }
}
// The Item List and the inventory of Change Equipment are the same parts. Every state either page was recorded in (Dec 22,
// each picture of R and back, L and back, the way in and out), with the other page opened before it and without.
static void test_whose_item_list(){
    namespace gear=viewer_party_equipment;namespace pages=viewer_unit_pages;
    enum Whose {list,equipment,parent};
    struct Row {int frame;bool slots;uint32_t line,items,info,use,step;bool input;Whose whose;bool shown,over;};
    constexpr Row rows[]={
        // the Item List, nothing before it: at rest, R going, between, Item Info, back, the sort question
        {4513,false,0x23,7,0,2,0,true,list,true,false},{4521,false,0x23,0x107,0,2,0,true,list,true,false},
        {4530,false,0x23,3,0,2,0,true,list,false,false},{4536,false,0x20,3,0x11f,2,0,true,list,false,true},
        {4542,false,0x20,3,7,2,0,true,list,false,true},{4596,false,0x20,3,3,2,0,true,list,false,false},
        {4601,false,0x20,0x107,3,2,0,true,list,true,false},{4919,false,0x20,7,3,2,0,false,list,true,false},
        {9315,false,0x20,3,7,2,1,true,list,false,true},     // Item Info, its jobs (L) and back
        {7180,true,0x20,7,3,2,1,true,list,true,false},      // the same with the list up again
        {7196,true,0x20,0x107,3,2,1,true,list,true,false},  // and the list on its way out
        {5183,false,0x23,3,3,1,0,true,parent,false,false},
        // after Change Equipment: coming in, at rest, R, between, back, going out
        {4892,true,0x23,3,3,1,0,true,parent,false,false},{4899,true,0x23,0x107,3,1,0,true,list,true,false},
        {4909,true,0x23,7,3,1,0,true,list,true,false},{5121,true,0x23,7,3,2,0,true,list,true,false},
        {5138,true,0x23,3,3,2,0,true,list,false,false},{5144,true,0x20,3,0x107,2,0,true,list,false,true},
        {5150,true,0x20,3,7,2,0,true,list,false,true},{5204,true,0x20,3,3,2,0,true,list,false,false},
        {5224,true,0x20,7,3,2,0,true,list,true,false},{5261,true,0x20,0x107,3,2,0,true,list,true,false},
        {5269,true,0x20,0x107,3,1,0,true,list,true,false},{5300,true,0x23,3,3,1,0,true,parent,false,false},
        // Change Equipment: slots, inventory coming in, at rest, R, between, its jobs and back (step 0), going out
        {4443,true,0x20,3,3,1,2,false,equipment,false,false},{4458,true,0x20,0x107,3,1,1,false,equipment,false,false},
        {4539,true,0x20,7,3,1,1,false,equipment,false,false},{4556,true,0x20,3,3,1,1,false,equipment,false,false},
        {4563,true,0x20,3,0x11f,1,1,false,equipment,false,false},{4569,true,0x20,3,7,1,1,false,equipment,false,false},
        {4626,true,0x20,7,3,1,0,false,equipment,false,false},{4547,true,0x20,0x107,3,1,0,false,equipment,false,false},
        {4785,true,0x20,3,3,1,0,false,equipment,false,false},{4798,true,0x23,3,3,1,0,true,parent,false,false}};
    for(const auto& row:rows){
        std::vector<uint8_t> ram(viewer_shop::ram_size);
        auto word=[&](uint32_t address,uint32_t value){std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);};
        std::vector<uint32_t> types{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14};
        if(row.slots){types.push_back(0x021367e4);types.push_back(0x020deb14);}
        for(uint32_t type:{0x02139d68u,0x020deb14u,0x0213ae54u,0x0213ae54u})types.push_back(type);
        if(row.info)types.push_back(0x021385e8);
        set_open_part_count(word,static_cast<uint32_t>(types.size()));
        for(uint32_t i=0;i<types.size();++i){
            const uint32_t object=0x02030000+0x400*i;
            word(0x02130fc8+4*i,object);word(object,types[i]);word(object+8,0x02060000+0x200*i);
            word(object+0x78,types[i]==0x02139d68?row.items:types[i]==0x021385e8?row.info:3);
        }
        link_menu(ram);
        word(0x02030000+5*0x400+0x7c,row.line);if(row.slots)word(0x02030000+8*0x400+0x7c,0x22);
        word(0x0213263c,row.use);word(0x021326d4,row.step);word(0x021299f0,row.input?0x02070000:0);
        // The upper screen's button line stays on R and goes on B, in the same picture as the list.
        const bool back=row.frame==5261 || row.frame==5269 || row.frame==7196;
        // It moves in the first pictures of B, while the item is still the Item List's, and is gone afterwards.
        const uint32_t line_state=back?(row.use==2?0x107u:3u):row.whose==parent?3u:7u;
        word(0x02030000+0x400*(row.slots?10:8)+0x78,line_state);word(0x02030000+0x400*(row.slots?10:8)+0x7c,0x49);
        const auto whose=menu_owner(ram.data());
        const auto own=pages::items({ram.data()});
        const auto want=row.whose==list?Owner::item_list:row.whose==equipment?Owner::equipment:Owner::roster;
        if(whose!=want || own.open!=(row.whose==list) || own.list!=row.shown || own.info!=row.over || own.leaving!=back)
            std::printf("picture %d: owner %d, open %d list %d info %d leaving %d\n",row.frame,int(whose),own.open,own.list,own.info,own.leaving);
        CHECK(whose==want);
        CHECK(own.open==(row.whose==list) && own.list==row.shown && own.info==row.over && own.leaving==back);
        // The Item List always has the roster behind it, whatever step the game stands at. The inventory of Change
        // Equipment has not, though it is the same list.
        if (row.whose == list) {
            CHECK(viewer_selected_unit::is_roster_behind({ram.data()}));
        }
        if (row.whose == equipment && row.step != 0) {
            CHECK(!viewer_selected_unit::is_roster_behind({ram.data()}));
        }
        if(row.whose==list){const auto state=gear::read({ram.data()});CHECK(state.page==gear::Page::none && !state.refused);}
        if(row.whose==equipment && row.info==7)CHECK(gear::read({ram.data()}).page==gear::Page::info);
        check_any_place(ram, whose);
    }
}
// On the way in the upper screen's button line moves as it does on B. The page is not leaving then.
static void test_coming_in_is_not_leaving() {
    namespace pages = viewer_unit_pages;
    pages::Parts parts;
    parts.ok = true;
    parts.part[pages::item_list] = parts.line[pages::info_line] = 1;
    parts.line[pages::page_line] = 0x23;
    parts.state[pages::item_list] = parts.line_state[pages::info_line] = 0x107;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    const auto write_word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof value);
    };
    write_word(pages::item_use, 1);
    const auto coming = pages::items({ram.data()}, parts);
    CHECK(coming.open && !coming.leaving && coming.changing);
    write_word(pages::item_use, 2);
    const auto going = pages::items({ram.data()}, parts);
    CHECK(going.open && going.leaving && !going.changing);
}
// The Item List of a battle has the same parts, but no Unit Menu with a record around them. The states and directions are
// those of one recorded visit (picture numbers in front).
static void test_item_list_in_a_battle() {
    namespace pages = viewer_unit_pages;
    struct State { uint32_t flags, direction; };
    constexpr State away{3, 1}, at_rest{7, 3}, coming{0x107, 2}, going{0x107, 4};
    struct Visit {
        int picture;
        State list, info, line;
        bool is_list, is_info, is_leaving, is_changing;
    };
    const Visit visit[] = {
        {10824, coming, away, coming, true, false, false, true},     // X, Item List
        {10840, at_rest, away, at_rest, true, false, false, false},
        {11240, going, away, at_rest, true, false, false, true},     // R
        {11250, away, away, at_rest, false, false, false, true},
        {11400, away, at_rest, at_rest, false, true, false, false},  // Item Info
        {11584, away, going, at_rest, false, true, false, true},     // B
        {11590, away, away, at_rest, false, false, false, true},
        {11600, coming, away, at_rest, true, false, false, true},
        {11700, at_rest, away, at_rest, true, false, false, false},
        {11737, going, away, going, true, false, true, false},       // B again
        {11746, going, away, away, true, false, true, false},
    };
    constexpr uint32_t battle_word = 0x0212ee24, recorded_word = 0x01000002;
    constexpr uint32_t list_kind = 0x02139d68, info_kind = 0x021385e8, words_kind = 0x0213ae54, line_kind = 0x020deb14;
    for (const Visit& now : visit) {
        std::vector<uint8_t> ram(viewer_shop::ram_size);
        const auto write_word = [&](uint32_t address, uint32_t value) {
            std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof value);
        };
        uint32_t count = 0;
        const auto add_part = [&](uint32_t kind, State state, uint32_t text = 0) {
            const uint32_t object = 0x02030000 + 0x400 * count;
            write_word(viewer_parts::list + 4 * count, object);
            write_word(object, kind);
            write_word(object + 0x78, state.flags);
            write_word(object + 0x7c, text);
            ram[object + 0x62 - viewer_shop::ram_base] = static_cast<uint8_t>(state.direction);
            write_word(viewer_parts::list_count, ++count);
        };
        for (const uint32_t battle_kind : {0x020dd464u, 0x020de3a4u, 0x020def9cu, 0x020ddc10u}) {
            add_part(battle_kind, at_rest);
        }
        add_part(line_kind, now.info, 0x20);
        add_part(line_kind, now.line, 0x49);
        write_word(pages::item_use, 2);
        write_word(battle_word, recorded_word);
        CHECK(menu_owner(ram.data()) == Owner::unknown); // the item is ready some pictures before the list is there

        add_part(list_kind, now.list);
        add_part(words_kind, now.list);
        add_part(words_kind, now.list);
        add_part(info_kind, now.info);
        const auto own = pages::items({ram.data()});
        const auto page = viewer_item_pages::of_item_list({ram.data()});
        if (!own.open || own.list != now.is_list || own.info != now.is_info || own.leaving != now.is_leaving ||
            own.changing != now.is_changing) {
            std::printf("picture %d: open %d list %d info %d leaving %d changing %d\n", now.picture, own.open, own.list,
                        own.info, own.leaving, own.changing);
        }
        CHECK(menu_owner(ram.data()) == Owner::item_list);
        CHECK(own.open && own.list == now.is_list && own.info == now.is_info);
        CHECK(own.leaving == now.is_leaving && own.changing == now.is_changing);
        CHECK(page.is_open && page.list.is_at_rest == (now.list.flags == at_rest.flags));
        CHECK(page.info.is_at_rest == (now.info.flags == at_rest.flags) && page.is_leaving == now.is_leaving);

        write_word(battle_word, 0); // elsewhere these parts say nothing without the menu
        CHECK(!pages::items({ram.data()}).open);
    }
}
// The way in and out over a battle: how far the page is told to go. The rows are those of a recorded visit.
class BattleVisit {
public:
    enum class Way { closed, coming, at_rest, going };

    State state;

    // rows: from the list's place to where it is on the screen now, -1 if it is not there.
    void show(Way way, int rows) {
        const Canvas lower = lower_screen(rows);
        const auto ram = memory(way);
        state.update(blank_.data(), lower.data(), shop_, nullptr, nullptr, false, ram.data());
    }

private:
    Canvas blank_ = Canvas(ds_pixels, 0x101820);
    viewer_shop::Tracker shop_;

    Canvas lower_screen(int rows) const {
        Canvas lower = blank_;
        if (rows < 0) {
            return lower;
        }
        const int top = 23 + rows;
        const auto set = [&](int x, int y, uint32_t pixel) {
            if (y < 192) {
                lower[static_cast<size_t>(y) * ds_width + x] = pixel;
            }
        };
        for (const int x : {30, 90, 230}) {
            set(x, top - 1, panel_outline);
            set(x, top, 0x71baeb);
            for (int row = 3; x != 230 && row < 13; ++row) {
                set(x, top + row, 0x0c1c86);
            }
        }
        return lower;
    }

    static std::vector<uint8_t> memory(Way way) {
        std::vector<uint8_t> ram(viewer_shop::ram_size);
        const auto write_word = [&](uint32_t address, uint32_t value) {
            std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof value);
        };
        write_word(0x0212ee24, 0x01000002); // a battle
        write_word(viewer_unit_pages::item_use, 2);
        if (way == Way::closed) {
            return ram;
        }
        const uint32_t flags = way == Way::at_rest ? 7 : 0x107;
        const uint8_t direction = way == Way::coming ? 2 : way == Way::going ? 4 : 3;
        uint32_t count = 0;
        for (const uint32_t kind : {0x020deb14u, 0x02139d68u}) { // the upper screen's line of buttons, the list
            const uint32_t object = 0x02030000 + 0x400 * count;
            write_word(viewer_parts::list + 4 * count, object);
            write_word(object, kind);
            write_word(object + 0x78, flags);
            write_word(object + 0x7c, 0x49);
            ram[object + 0x62 - viewer_shop::ram_base] = direction;
            write_word(viewer_parts::list_count, ++count);
        }
        return ram;
    }
};

// The game's list is closed. The page has the pictures it needs for its way at most, and is then forgotten.
static void check_page_ends(BattleVisit& visit) {
    using Way = BattleVisit::Way;
    for (unsigned picture = 0; picture < State::pictures_to_leave_battle; ++picture) {
        visit.show(Way::closed, -1);
        CHECK(visit.state.visible && visit.state.slide == State::whole_way_down && !visit.state.list_moving);
    }
    visit.show(Way::closed, -1);
    CHECK(!visit.state.visible && visit.state.slide == 0);
}

static BattleVisit visit_with_page_at_rest() {
    BattleVisit visit;
    visit.state.visible = visit.state.was_item_list = visit.state.has_whole_list = true;
    visit.state.page = Page::list;
    visit.state.canvas.assign(static_cast<size_t>(width) * viewer_clan::height, 0xe7cb8e);
    return visit;
}

static void test_item_list_leaves_a_battle() {
    using Way = BattleVisit::Way;
    BattleVisit visit = visit_with_page_at_rest();
    State& page = visit.state;
    for (const int rows : {2, 5, 10, 17, 26, 37, 50, 64, 80, 97, 114, 133, 153}) { // 10973-10985
        visit.show(Way::going, rows);
        CHECK(page.visible && page.list_moving && page.slide == rows && page.coming == 0);
    }
    visit.show(Way::going, -1); // below the screen, but not closed yet
    CHECK(page.slide == State::whole_way_down && page.list_moving);
    check_page_ends(visit);

    // R: the list goes as well, but the upper screen's line of buttons stays, and so does the page.
    BattleVisit to_item_info = visit_with_page_at_rest();
    to_item_info.show(Way::at_rest, 40);
    CHECK(to_item_info.state.visible && to_item_info.state.slide == 0);
}

// B while the page is still coming in, and A again before it has gone.
static void test_quick_b_and_a_in_a_battle() {
    using Way = BattleVisit::Way;
    BattleVisit visit;
    State& page = visit.state;
    visit.show(Way::coming, 163); // the game's line of buttons is still above the rim of our page
    CHECK(!page.visible && page.hold_previous_parent);
    for (const int rows : {133, 105, 80}) {
        visit.show(Way::coming, rows);
        CHECK(page.visible && page.coming == rows && page.slide == 0 && page.list_moving);
    }
    for (const int rows : {97, 114, 133, 153}) { // it turns round where it is
        visit.show(Way::going, rows);
        CHECK(page.visible && page.coming == rows);
    }
    visit.show(Way::going, -1); // and does not stand there whole in the end
    CHECK(page.visible && page.coming == 0 && page.slide == State::whole_way_down);
    visit.show(Way::closed, -1);
    CHECK(page.visible && page.slide == State::whole_way_down);

    visit.show(Way::coming, 163);
    CHECK(!page.visible && page.hold_previous_parent && page.slide == 0);
    visit.show(Way::coming, 133);
    CHECK(page.visible && page.coming == 133 && page.slide == 0);
    for (const int rows : {97, 153}) {
        visit.show(Way::going, rows);
    }
    visit.show(Way::going, -1);
    check_page_ends(visit);

    // The page stands, but the list has never been read with its description.
    BattleVisit early = visit_with_page_at_rest();
    early.state.has_whole_list = false;
    early.show(Way::going, 26);
    CHECK(early.state.slide == 26);
    early.show(Way::going, -1);
    check_page_ends(early);
}
// Called with both lists idle after Back. The Jobs and inventory cards must ignore input.
static void check_inventory_return(std::vector<uint8_t>& ram) {
    namespace gear = viewer_party_equipment;
    namespace room = viewer_fitting_room;
    const auto word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof(value));
    };
    constexpr uint32_t record = room::roster_addr + 2 * room::unit_record_size;
    constexpr uint32_t other = record + room::unit_record_size;
    for (uint32_t unit : {record, other}) {
        word(unit + 6, 3);
        word(unit + 9, 4);
        word(unit + 12, 12);
        word(unit + 0x1a, 7);
        word(unit + 0x34, (90u << 16) | 80);
        word(unit + 0x44, 10);
    }
    word(room::unit_ptr_addr, record);
    gear::View live;
    live.unit_record = record;
    live.visible = true;
    live.drawn = gear::View::jobs_card;
    live.canvas.assign(optimize_resume::pixels, 0x123456);
    live.rebuilding = 15;
    optimize_resume::Prompt saved;
    constexpr uint64_t frame = 80;
    saved.remember(live, ram.data(), frame);
    Canvas sides{0};
    saved.append(sides, frame);
    CHECK(sides.size() == 4 + optimize_resume::card_words && sides[1] == optimize_resume::inventory_tag);
    const auto load = [&](uint64_t now, gear::View& view) {
        optimize_resume::Prompt pending;
        constexpr size_t edges = sizeof(uint32_t);
        CHECK(pending.read(sides.data(), sides.size() * sizeof(uint32_t), edges, frame) == edges);
        return pending.restore(view, ram.data(), now);
    };
    const Canvas blank(256 * 192);
    for (int delay : {0, 1}) {
        gear::View view;
        CHECK(load(frame + delay, view));
        view.update(blank.data(), blank.data(), nullptr, 0, {}, {}, {}, ram.data());
        CHECK(view.visible && view.hits.pieces.empty() && view.canvas == live.canvas);
        CHECK(view.rebuilding == 15 + delay && view.drawn == live.drawn);
        // INV1 may hold an older layout. It never lends its old controls to the live inventory.
        for (int count = view.rebuilding; count < gear::View::max_rebuild; ++count) {
            view.update(blank.data(), blank.data(), nullptr, 0, {}, {}, {}, ram.data());
            CHECK(view.visible && view.hits.pieces.empty());
        }
        view.update(blank.data(), blank.data(), nullptr, 0, {}, {}, {}, ram.data());
        CHECK(!view.visible && view.hits.pieces.empty());
        Canvas expired;
        CHECK(!view.save_inventory(expired, ram.data()));
    }
    gear::View rejected;
    CHECK(!load(frame + 2, rejected));
    word(room::unit_ptr_addr, other);
    CHECK(!load(frame, rejected));
    word(room::unit_ptr_addr, record);
    sides[3] = gear::View::slots_card;
    CHECK(!load(frame, rejected));
    sides[3] = gear::View::inventory_card;
    CHECK(load(frame, rejected) && rejected.drawn == gear::View::inventory_card);
    rejected.reset();
    sides[2] = gear::View::max_rebuild + 1;
    CHECK(!load(frame, rejected) && !rejected.visible);
}

static void test_party_equipment_owner(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14,0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    constexpr uint32_t slot=0x02038000,item=0x02039000,manager=0x0203a000,message=0x0203b000;
    constexpr uint32_t count=0x021310a8,step=0x021326d4;
    for(unsigned i=0;i<13;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);
    word(message+0x68c,0x0505);word(message+0x6a4,8); // the Unit Menu's five commands
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(10)+0x7c,0x49);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,1);
    word(widget(9)+8,item);word(item,0x020b31e8);word(item+0x9c,11);word(item+0xa4,0x00040002);
    word(count,13);link_menu(ram);
    auto read=[&]{return gear::read({ram.data()});};
    CHECK(gear::read({nullptr}).page==gear::Page::none);
    word(count,9);word(step,2);word(widget(7)+0x78,7);word(slot+0xc4,0x10);
    auto result=read();
    CHECK(result.page==gear::Page::slots && result.interactive && result.row==1 && result.slot==1);
    word(0x021299f0,message);word(message+0x270,0x610);word(message+0x10,0x00480100);
    CHECK(read().page==gear::Page::slots && read().interactive); // Parked parent after cycling units.
    word(message+0x14,0x00640062);CHECK(read().page==gear::Page::slots && read().interactive); // The Spanish list is 98 wide.
    word(message+0x14,0x00540062);CHECK(read().page==gear::Page::none); // five commands do not fit into 84 rows
    // Equip Units, before a battle or from Dispatch, has no Dismiss Unit: four commands, 84 rows.
    word(message+0x68c,0x0404);word(message+0x6a4,0);
    CHECK(read().page==gear::Page::slots && read().interactive);
    word(message+0x14,0x00640064);CHECK(read().page==gear::Page::none);
    word(message+0x68c,0x0505);word(message+0x6a4,8);
    word(message+0x10,0x0048009c);CHECK(read().page==gear::Page::none);
    word(message+0x10,0x00480100);word(message+0x288,2);CHECK(read().page==gear::Page::none);
    word(message+0x288,0);word(0x021299f0,0);word(message+0x270,0x600);
    word(slot+0x9c,4);CHECK(read().page==gear::Page::none);
    word(slot+0x9c,6);word(slot+0xc4,0);  // L/R to another unit: picker unfocused, no window (2921-2924)
    CHECK(read().page==gear::Page::slots && read().closing && !read().interactive && !read().rebuild);
    word(widget(7)+0x78,3);CHECK(read().closing && !read().interactive);
    word(widget(7)+0x78,0x107);CHECK(read().page==gear::Page::slots && read().closing && !read().rebuild); // greying
    word(widget(7)+0x78,3);
    word(count,13);word(step,1);word(widget(9)+0x78,0x11f);
    CHECK(read().opening && !read().interactive);
    word(widget(9)+0x78,0x107);word(item+0xc4,0x10);CHECK(read().opening && !read().interactive);
    word(widget(9)+0x78,7);result=read();
    CHECK(result.page==gear::Page::inventory && result.interactive && result.slot==1);
    CHECK(result.first==4 && result.row==6 && result.length==11);
    word(item+0xc4,0);CHECK(read().opening && !read().interactive); // Shoulder changes the original jobs page.
    word(item+0xc4,0x10);
    word(slot+0xc4,0x10);CHECK(read().page==gear::Page::none); // Dual focus.
    word(slot+0xc4,0);word(item+0x9c,6);CHECK(read().page==gear::Page::none);
    word(item+0x9c,11);word(widget(9)+8,0x023ffffc);CHECK(read().page==gear::Page::none);
    word(widget(9)+8,item);word(0x021299f0,message);CHECK(read().page==gear::Page::none && read().refused);
    word(0x021299f0,0);word(message+0x270,0x1066);CHECK(read().page==gear::Page::none);
    word(message+0x270,0x600);word(message+4,message);CHECK(read().page==gear::Page::none);
    word(message+4,0);word(widget(3),0x020ddc10);CHECK(read().page==gear::Page::none); // Another menu.
    word(widget(3),types[3]);word(step,0);word(widget(9)+0x78,0x107);word(item+0xc4,0);
    CHECK(read().page==gear::Page::inventory && read().closing && !read().interactive);
    word(widget(9)+0x78,3);word(widget(7)+0x78,0x107);
    CHECK(read().page==gear::Page::slots && read().closing && !read().interactive);
    // Back from the inventory: both lists idle while the game rebuilds its screens (weapon route 2826-2850).
    word(widget(7)+0x78,3);result=read();
    CHECK(result.page==gear::Page::slots && result.rebuild && !result.interactive && !result.opening);
    check_inventory_return(ram);
    word(step,2);word(widget(7)+0x78,0x107);word(slot+0xc4,0x10);   // the picker slides back in (2855-2857)
    CHECK(read().page==gear::Page::slots && !read().interactive && !read().rebuild);
    word(step,0);word(widget(7)+0x78,3);word(slot+0xc4,0);
    word(0x021299f0,message);word(message+0x270,0x610);word(message+0x10,0x00480100);
    result=read();  // Back to the Unit Menu: cached controls, its parked command window focused (3045-3060)
    CHECK(result.page==gear::Page::slots && result.leaving && !result.rebuild && !result.interactive);
    word(widget(5)+0x7c,0x23);word(widget(7)+0x78,7);word(slot+0xc4,0x10);word(step,2);
    CHECK(read().page==gear::Page::none); // Unit Menu footer already owns the screen.
}
// The question hides part of the slots page. A saved copy belongs to just that selection.
static void check_restored_optimize(std::vector<uint8_t> ram, const Canvas& lower, uint32_t slot, uint32_t ask) {
    namespace gear = viewer_party_equipment;
    namespace room = viewer_fitting_room;
    const auto word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof(value));
    };
    word(ask + 0x10, 0x0010000f);
    word(ask + 0x1a8, viewer_prompt::full);
    constexpr uint32_t record = room::roster_addr + 2 * room::unit_record_size;
    constexpr uint32_t other = record + room::unit_record_size;
    for (uint32_t unit : {record, other}) {
        word(unit + 6, 3); // job
        word(unit + 9, 4); // unit number
        word(unit + 12, 12); // name
        word(unit + 0x1a, 7); // level
        word(unit + 0x34, (90u << 16) | 80);
        word(unit + 0x44, 10);
        CHECK(room::read_unit({ram.data()}, unit).ok);
    }
    word(room::unit_ptr_addr, record);
    const Canvas upper(ds_pixels, 0x102030);
    const room::Tracker tracker;
    const viewer_law::Assets assets;
    const viewer_shop::IconMemory icons;
    const auto draw = [&](gear::View& view) {
        view.update(upper.data(), lower.data(), nullptr, 0, tracker, assets, icons, ram.data());
        CHECK(view.visible && view.question_held && !view.native_pair && view.layout_id() == gear::View::slots_card);
        CHECK(view.hits.pieces.size() == 1);
        for (int x : {60, 180}) {
            const auto tap = viewer_clan::touch(view.hits, viewer_clan::width, viewer_clan::height, x, 70);
            CHECK(tap.x == x && tap.y == 192 + 70);
        }
    };
    gear::View live;
    live.visible = true;
    live.drawn = gear::View::slots_card;
    live.unit_record = record;
    live.slot_owner = gear::View::optimize_owner(room::read_unit({ram.data()}, record));
    live.canvas.assign(viewer_clan::width * viewer_clan::height, 0x808080);
    live.canvas.back() = 0x6284a6;
    live.plain = live.canvas;
    draw(live);
    CHECK(!live.restored_question && live.canvas.front() == 0x404040);

    // The same full-size picture can appear before and after the game takes an answer.
    const auto check_passive_question = [&](gear::View view) {
        constexpr uint32_t opening_mode = 0x166;
        constexpr uint32_t open_mode = 0x176;
        constexpr uint32_t opening_phase = 2;
        constexpr uint32_t answered_phase = 4;
        constexpr uint32_t waiting_phase = 7;
        const auto update = [&](uint32_t mode, uint32_t phase, uint32_t focus) {
            word(ask + viewer_message_windows::mode_offset, mode);
            word(ask + viewer_message_windows::phase_offset, phase);
            word(viewer_unit_pages::input_window, focus);
            view.update(upper.data(), lower.data(), nullptr, 0, tracker, assets, icons, ram.data());
            CHECK(view.visible && !view.native_pair && view.canvas == live.canvas);
        };
        update(open_mode, answered_phase, ask);
        CHECK(view.hits.pieces.empty());
        update(opening_mode, opening_phase, 0);
        CHECK(view.hits.pieces.empty());
        update(open_mode, waiting_phase, ask);
        CHECK(view.hits.pieces.size() == 1);
    };
    check_passive_question(live);

    constexpr uint64_t frame = 80;
    constexpr size_t edges = sizeof(uint32_t);
    optimize_resume::Prompt saved;
    saved.remember(live, ram.data(), frame);
    Canvas sides{0x123456};
    saved.append(sides, frame);
    CHECK(sides.size() == 2 + optimize_resume::card_words && sides[1] == optimize_resume::tag);
    const auto load = [&](gear::View& view, uint64_t now) {
        optimize_resume::Prompt pending;
        CHECK(pending.read(sides.data(), sides.size() * sizeof(uint32_t), edges, frame) == edges);
        const bool restored = pending.restore(view, ram.data(), now);
        CHECK(pending.words.empty());
        return restored;
    };
    for (bool warm : {false, true}) {
        gear::View loaded;
        if (warm) {
            loaded = live;
            loaded.held.back() = 0;
            loaded.reset();
        }
        CHECK(load(loaded, warm ? frame : frame + 1));
        draw(loaded);
        CHECK(loaded.restored_question && loaded.held == live.held && loaded.canvas == live.canvas);
        CHECK(loaded.save_optimize(ram.data()) == live.save_optimize(ram.data()));
        // OPT1 may contain a retired slots layout. The live prompt remains the only touch target.
        for (int count = 0; count <= gear::View::max_after_question; ++count) {
            draw(loaded);
            constexpr int below_question = 104;
            for (int x : {60, 180}) {
                const auto tap = viewer_clan::touch(loaded.hits, viewer_clan::width, viewer_clan::height,
                                                    x, below_question);
                CHECK(tap.y < 0);
            }
        }
        // A second save while waiting must preserve the same undimmed backdrop, not the current overlay.
        optimize_resume::Prompt again;
        again.remember(loaded, ram.data(), frame);
        CHECK(again.words == saved.words);
        check_passive_question(loaded);
        loaded.leave();
        CHECK(!loaded.question_held && loaded.hits.pieces.empty());
        again.remember(loaded, ram.data(), frame + 1);
        CHECK(again.words.empty());
    }

    const auto reject = [&](uint64_t now) {
        gear::View loaded;
        CHECK(!load(loaded, now));
        CHECK(!loaded.restored_question && !loaded.question_held && loaded.hits.pieces.empty());
    };
    reject(frame + 2);
    word(room::unit_ptr_addr, other); // same fields in a different roster entry
    reject(frame);
    word(room::unit_ptr_addr, record);
    word(record + 0x44, 11); // same unit, different equipment
    reject(frame);
    word(record + 0x44, 10);
    word(slot + 0xa4, 4); // cursor moved off Optimize
    reject(frame);
}

// The Optimize question (spare RAM, build 23, frames 2972-3092) is the one
// window allowed over the settled slots page; Help and other windows are not.
static void test_equipment_question(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14};
    constexpr uint32_t slot=0x02038000,manager=0x0203a000,message=0x0203b000,ask=0x0203c000;
    for(unsigned i=0;i<9;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    set_open_part_count(word,9);word(0x021326d4,2);
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);word(message+4,ask);
    word(message+0x68c,0x0505);word(message+0x6a4,8); // the Unit Menu's five commands
    word(ask,message);word(ask+0x274,ask);word(ask+0x270,0x176);word(ask+0x288,7);
    word(ask+0x10,0x0010000f);word(ask+0x14,0x004800e2);word(0x021299f0,ask);
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(7)+0x78,7);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,5);
    link_menu(ram);
    auto read=[&]{return gear::read({ram.data()});};
    auto r=read();
    CHECK(r.page==gear::Page::question && !r.interactive && r.question==gear::Question::open);
    CHECK(r.box_x==15 && r.box_y==16 && r.box_w==226 && r.box_h==72 && r.row==5);
    word(ask+0x288,4);CHECK(read().question==gear::Question::open);      // answered, box still up
    word(ask+0x288,2);CHECK(read().page==gear::Page::none);
    word(ask+0x288,0);word(ask+0x270,0x166);word(0x021299f0,0);
    CHECK(read().question==gear::Question::opening);
    word(ask+0x288,2);CHECK(read().question==gear::Question::opening); // phases 0-2 while opening
    word(ask+0x288,0);
    word(ask+0x270,0x170);word(ask+0x288,4);word(0x021299f0,ask);
    CHECK(read().question==gear::Question::closing);
    word(ask+0x270,0x176);
    word(slot+0xc4,0x10);CHECK(read().page==gear::Page::none);            // list focused: not this question
    word(slot+0xc4,0);word(ask+0x274,0);CHECK(read().page==gear::Page::none);
    word(ask+0x274,ask);word(ask+0x270,0x1066);word(ask+0x288,2);word(0x021299f0,0);
    CHECK(read().page==gear::Page::none);                                 // not the page's own Help window
    word(ask+0x270,0x176);word(ask+0x288,7);word(0x021299f0,ask);word(0x021326d4,1);
    CHECK(read().page==gear::Page::none);
    word(0x021326d4,2);word(ask+0x10,0x001000a0);CHECK(read().page==gear::Page::none); // off the screen

    // Drawing: background at the ring and corners stays the (halved) card.
    std::vector<uint32_t> lower(256*192,0x4d4934);
    gear::State s;s.page=gear::Page::question;s.box_x=15;s.box_y=16;s.box_w=226;s.box_h=72;
    for(int y=18;y<86;++y)for(int x=17;x<239;++x)lower[y*256+x]=0x247d86;
    for(int x=17;x<239;++x)lower[17*256+x]=lower[86*256+x]=0;
    for(int y=18;y<86;++y)lower[y*256+16]=lower[y*256+239]=lower[y*256+240]=0;
    for(int x=18;x<241;++x)lower[87*256+x]=0;
    std::vector<uint32_t> c(viewer_clan::width*viewer_clan::height,0x808080);
    gear::dim(c);CHECK(c[0]==0x404040);
    viewer_clan::Layout hits;
    CHECK(gear::question_box(c,hits,lower.data(),s));
    CHECK(c[50*viewer_clan::width+100]==0x247d86 && c[50*viewer_clan::width+16]==0);
    CHECK(c[17*viewer_clan::width+16]==0x404040);      // rounded corner shows the card
    CHECK(c[16*viewer_clan::width+100]==0x404040);     // the window's outer ring is not copied
    CHECK(c[50*viewer_clan::width+240]==0 && c[50*viewer_clan::width+241]==0x404040);
    const auto tap=viewer_clan::touch(hits,viewer_clan::width,viewer_clan::height,60,70);
    CHECK(tap.x==60 && tap.y==192+70);
    check_restored_optimize(ram, lower, slot, ask);
    lower[40*256+16]=0x247d86;                         // outline not complete yet (opening)
    CHECK(!gear::question_box(c,hits,lower.data(),s) && hits.pieces.empty());

    // Opening and closing (spare RAM equip23: 1536 at 2972, 3840 at 2975, 1792 at 3085, 0 at 3088): the box and
    // the dimming at the game's own size. The full box has the settled outline, 16-239 x 17-86.
    word(ask+0x10,0x0010000f);word(ask+0x270,0x166);word(ask+0x288,0);word(0x021299f0,0);word(ask+0x1a8,1536);
    CHECK(read().question==gear::Question::opening && read().prompt==1536);
    word(ask+0x270,0x176);word(ask+0x288,4);word(0x021299f0,ask);word(ask+0x1a8,1792);
    CHECK(read().question==gear::Question::open && read().prompt==1792);
    word(ask+0x270,0x170);word(ask+0x1a8,0);CHECK(read().question==gear::Question::closing && read().prompt==0);
    const auto outline=gear::question_outline(s);
    CHECK(outline.x==16 && outline.y==17 && outline.x+outline.w-1==239 && outline.y+outline.h-1==86);
    int seen_w=0;
    for(int size:{768,1536,2304,3072,3840,4096}){
        std::fill(c.begin(),c.end(),0x808080);gear::dim(c,size);gear::moving_box(c,outline,size);
        CHECK(std::abs(int(c[0]&255)-(128-64*size/4096))<=1);
        int left_rim=-1,right_rim=-1;
        for(int x=0;x<256;++x)if(c[51*viewer_clan::width+x]==0x123449){
            if(left_rim<0)left_rim=x;
            right_rim=x;
        }
        const int box_width=right_rim-left_rim+1;
        CHECK(box_width>seen_w && std::abs(box_width-224*size/4096)<=1);
        seen_w=box_width;
    }
    CHECK(seen_w==224);
    // One layout for the presenter: no eight-picture dissolve beside the game's own six.
    gear::View v;v.drawn=gear::View::slots_card;
    v.seen=gear::Page::question;CHECK(v.layout_id()==gear::View::slots_card);
}
// Change Equipment's slots page in memory, with its Help open and the cursor on the third slot.
static void put_slots_page_with_help(std::vector<uint8_t>& ram) {
    const auto word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
    };
    const auto widget = [](unsigned i) { return 0x02030000u + 0x400 * i; };
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14};
    constexpr uint32_t slot=0x02038000,manager=0x0203a000,message=0x0203b000,help=0x0203c000;
    for(unsigned i=0;i<9;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    set_open_part_count(word,9);word(0x021326d4,2);
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);word(message+4,help);
    word(message+0x68c,0x0505);word(message+0x6a4,8); // the Unit Menu's five commands
    word(help,message);word(help+0x274,help);word(help+0x270,0x1066);word(help+0x288,2);
    word(help+0x10,0x00040002);word(help+0x14,0x004800fc);word(help+0x320,0xffffffff);
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(7)+0x78,7);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,2);word(slot+0xc4,0x10);
    link_menu(ram);
}
// The slots page's own Help window (main-PC RAM, build 25, frames 2542-2647): opening 0x1066 phase 0 with
// the list unfocused, open 0x1066 phase 2 with the list keeping input, closing 0x1067 unfocused.
static void test_equipment_help(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t slot=0x02038000,help=0x0203c000;
    put_slots_page_with_help(ram);
    auto read=[&]{return gear::read({ram.data()});};
    auto r=read();
    CHECK(r.page==gear::Page::slots && r.interactive && r.help==gear::Help::open && r.row==2);
    word(slot+0xa4,0);CHECK(read().row==0 && read().help==gear::Help::open);   // Help follows the slot
    word(help+0x288,0);word(slot+0xc4,0);r=read();                           // opening (2542-2549)
    CHECK(r.page==gear::Page::slots && !r.interactive && r.closing && r.help==gear::Help::opening);
    word(help+0x288,2);word(help+0x270,0x1067);r=read();                     // closing (2642-2646)
    CHECK(r.page==gear::Page::slots && !r.interactive && r.help==gear::Help::closing);
    word(help+0x1a8,2560);CHECK(read().prompt==2560);word(help+0x1a8,0);     // its size while it closes (2643)
    word(help+0x270,0x1066);word(slot+0xc4,0x10);
    word(0x021299f0,help);CHECK(read().page==gear::Page::none);              // owns input: not Help
    word(0x021299f0,0);word(help+0x320,0x00110010);CHECK(read().page==gear::Page::none); // has answers
    word(help+0x320,0xffffffff);word(help+0x10,0x0010000f);CHECK(read().page==gear::Page::none); // elsewhere
    word(help+0x10,0x00040002);word(0x021326d4,1);CHECK(read().page==gear::Page::none);
    word(0x021326d4,2);word(widget(7)+0x78,3);CHECK(read().page==gear::Page::none);
    word(widget(7)+0x78,7);CHECK(read().help==gear::Help::open);
    // Opened with the Unit Menu's Help on, that one is still closing over the page (4234-4240). The card before stays.
    word(help + 0x14, 0x003800fc);
    word(slot + 0xc4, 0);
    for (const uint32_t mode : {0x1066u, 0x1067u}) {
        for (const uint32_t flags : {0x107u, 7u}) {
            word(help + 0x270, mode);
            word(widget(7) + 0x78, flags);
            CHECK(read().page == gear::Page::slots && !read().interactive && !read().refused);
            CHECK(read().help == gear::Help::none);
        }
    }
    word(0x021326d4, 1);
    CHECK(read().page == gear::Page::none);

    // The box: the game's backing at 2,4 252x72, one line of lettering at DS x 10, rows 11-22.
    std::vector<uint32_t> lower(256*192,0x4d4934);
    for(int y=5;y<76;++y)for(int x=3;x<254;++x)lower[y*256+x]=0x247d86;
    for(int y=11;y<23;++y)for(int x=10;x<86;x+=2)lower[y*256+x]=0xcfe7df;
    viewer_law::Assets assets;const viewer_clan::DrawData d{&assets};
    std::vector<uint32_t> c(viewer_clan::width*viewer_clan::height,0x808080);
    viewer_clan::Layout hits;
    hits.map({135,53,105,16},133,21);hits.map({135,101,105,16},133,69);       // slot rows 0 and 3
    hits.map({118,69,119,16},136,35);  // the second row shifts left for a long name
    CHECK(gear::help_box(c,hits,d,lower.data()));
    CHECK(c[150*viewer_clan::width+100]==0x808080);                          // above the strip: the card
    CHECK(c[190*viewer_clan::width+200]==0x247d86);                          // the box fill
    bool letters=false;
    for(int y=161;y<211;++y)for(int x=5;x<80;++x)letters|=c[y*viewer_clan::width+x]==0xcfe7df;
    CHECK(letters);
    // The sign of an element between two words, higher and lower than the letters.
    for (int y = 10; y < 24; ++y) std::fill_n(lower.begin() + y * 256 + 90, 9, 0xefd700);
    std::fill(c.begin(), c.end(), 0x808080);
    CHECK(gear::help_box(c, hits, d, lower.data()));
    CHECK(std::count(c.begin(), c.end(), 0xefd700) == 14 * 9);
    for (int y = 10; y < 24; ++y) std::fill_n(lower.begin() + y * 256 + 90, 9, 0x247d86);
    CHECK(c[160*viewer_clan::width+300]==0x808080);                          // the strip's right part stays
    bool row0=false,row3=false;
    for(const auto& p:hits.pieces){row0|=p.source.y==53;row3|=p.source.y==101;}
    CHECK(!row0 && row3);                                                     // row 0 lies under the DS box
    for (const auto& piece : hits.pieces) CHECK(piece.source.y != 69);
    const auto tap=viewer_clan::touch(hits,viewer_clan::width,viewer_clan::height,100,190);
    CHECK(tap.x>=165 && tap.x<201 && tap.y>=192+177 && tap.y<192+190);       // the box closes Help (Y)
    // The widest and tallest possible text, including an element at the right edge.
    Canvas longest(ds_pixels, 0x4d4934), full(384 * 216, 0x808080);
    for (int y = 4; y < 76; ++y) std::fill_n(longest.begin() + y * 256 + 2, 252, 0x247d86);
    for (int y = 5; y < 75; ++y) {
        longest[y * 256 + 4] = longest[y * 256 + 250] = 0xcfe7df;
        longest[y * 256 + 251] = 0xefd700;
    }
    viewer_clan::Layout full_hits;
    int full_height = 0;
    CHECK(gear::help_box(full, full_hits, d, longest.data(), &full_height));
    const auto panel = gear::help_panel(full_height);
    CHECK(panel.y > gear::usual_slots.list.y + gear::usual_slots.list.h);
    for (int y = panel.y + 5; y < panel.y + 75; ++y) {
        CHECK(full[y * 384 + 3] == 0xcfe7df && full[y * 384 + 249] == 0xcfe7df);
        CHECK(full[y * 384 + 250] == 0xefd700);
        CHECK(full[y * 384 + gear::slot_meters.x] == 0x808080 && full[y * 384 + 271] == 0x808080);
    }
    CHECK(viewer_clan::touch(full_hits, 384, 216, 250, 190).y >= 192 + gear::help_key.y);
    CHECK(viewer_clan::touch(full_hits, 384, 216, 254, 190).y < 0);
    for(int i=1;i<4;++i)for(int y=11+16*i;y<23+16*i;++y)for(int x=10;x<200;x+=2)lower[y*256+x]=0xcfe7df;
    std::fill(c.begin(),c.end(),0x808080);
    CHECK(gear::help_box(c,hits,d,lower.data()));                            // four lines: taller box
    CHECK(c[155*viewer_clan::width+100]!=0x808080 && c[140*viewer_clan::width+100]==0x808080);
    // The bare box Help opens and closes with (route p-help: 2542-2547, 2642-2646; it popped at 2549 and
    // 2648) has the same frame as the settled one.
    int drawn=0;std::fill(c.begin(),c.end(),0x808080);CHECK(gear::help_box(c,hits,d,lower.data(),&drawn));
    auto bare=c;std::fill(bare.begin(),bare.end(),0x808080);
    gear::moving_box(bare,gear::help_panel(drawn),viewer_prompt::full);
    for(size_t i=0;i<c.size();++i)CHECK((c[i]==0x808080)==(bare[i]==0x808080) || i/viewer_clan::width<211u-drawn ||
                                        i%viewer_clan::width>=254);
    std::fill(bare.begin(),bare.end(),0x808080);gear::moving_box(bare,gear::help_panel(drawn),256);
    CHECK(std::all_of(bare.begin(),bare.end(),[](uint32_t p){return p==0x808080;}));
}
// The narrower card joins words of two DS lines into one of its own. The DS sets the lines of a description at uneven
// distances (letters end at rows 141, 155 and 168: run lrDE, 4345), and joined words still stand on one row.
static void test_joined_description_lines_stand_on_one_row() {
    constexpr uint32_t letter = 0xcfe7df, brown_letter = 0x563323;
    std::vector<uint32_t> screen(256 * 192, 0x3c2424);
    for (const int baseline : {141, 155, 168}) {
        for (int word_x = 8; word_x < 236; word_x += 38) {
            for (int x = word_x; x < word_x + 30; ++x) {
                const int last_row = x % 10 == 9 ? baseline + 2 : baseline; // the foot of a p or g
                for (int y = baseline - 7; y <= last_row; ++y) {
                    screen[y * 256 + x] = letter;
                }
            }
        }
    }
    Canvas card(384 * 216, 0);
    viewer_clan::Layout hits;
    Painter{card, hits, nullptr}.draw_wrapped(screen.data(), {6, 130, 246, 42}, 209, 85, 366);

    int first_row = -1, words = 0;
    for (int y = 80; y < 190; ++y) {
        int ended = 0;
        for (int x = 209; x < 372; ++x) {
            const auto i = static_cast<size_t>(y * 384 + x);
            ended += card[i] == brown_letter && card[i + 384] != brown_letter;
        }
        if (ended < 20) { // only feet end here
            continue;
        }
        if (first_row < 0) {
            first_row = y;
        }
        CHECK((y - first_row) % 14 == 0);
        words += ended / 27;
    }
    CHECK(words == 18);
}

// The kind of an item beside the list ("Light Armor"): the DS has its letters on rows 117 to 128, where the last row is the
// dark edge under a g. That row used to be missing.
static void test_kind_of_an_item_keeps_its_last_row() {
    constexpr uint32_t letter = 0xcfe7df, dark_edge = 0x1c243c, edge_on_card = 0xdcc08a;
    std::vector<uint32_t> screen(256 * 192, 0x3c5965);
    for (int x = 20; x < 26; ++x) {
        for (int y = 118; y <= 127; ++y) screen[static_cast<size_t>(y * 256 + x)] = letter;
        screen[static_cast<size_t>(128 * 256 + x)] = dark_edge;
    }
    Canvas card(384 * 216, 0);
    viewer_clan::Layout hits;
    Painter{card, hits, nullptr}.draw_description(screen.data(), {});
    constexpr int card_x = 208 + 20 - 4, card_y = 65 + 128 - 113;
    CHECK(card[static_cast<size_t>(card_y * 384 + card_x)] == edge_on_card);
}

// A kind that is longer than the card is wide goes on in a second line, with all of its letters, and what stands below it
// makes room. A kind that fits leaves the card as it was.
static void test_long_kind_of_an_item_has_two_lines() {
    constexpr uint32_t letter = 0xcfe7df, brown_letter = 0x563323, line_colour = 0xc39f66;
    constexpr int first_row_on_card = 65 + 118 - 113, line_step = 13, letter_rows = 8;
    const auto card_with_words = [&](std::initializer_list<Rect> words) {
        std::vector<uint32_t> screen(256 * 192, 0x3c5965);
        for (const Rect& word : words) {
            for (int y = word.y; y < word.y + word.h; ++y) {
                std::fill_n(screen.begin() + y * 256 + word.x, word.w, letter);
            }
        }
        Canvas card(384 * 216, 0);
        viewer_clan::Layout hits;
        Painter{card, hits, nullptr}.draw_description(screen.data(), {});
        return card;
    };
    const auto letters_in_row = [&](const Canvas& card, int y) {
        return std::count(card.begin() + y * 384, card.begin() + (y + 1) * 384, brown_letter);
    };
    const auto line_row = [&](const Canvas& card) {
        int y = 0;
        while (y < 215 && card[static_cast<size_t>(y * 384 + 300)] != line_colour) ++y;
        return y;
    };
    const Rect short_word{6, 118, 60, letter_rows}, second_word{70, 118, 80, letter_rows};
    const Rect word_past_the_edge{154, 118, 46, letter_rows};
    const Canvas fits = card_with_words({short_word, second_word});
    CHECK(letters_in_row(fits, first_row_on_card) == 140);
    CHECK(letters_in_row(fits, first_row_on_card + line_step) == 0);

    const Canvas too_long = card_with_words({short_word, second_word, word_past_the_edge});
    CHECK(letters_in_row(too_long, first_row_on_card) == 140);
    CHECK(letters_in_row(too_long, first_row_on_card + line_step) == 46);
    CHECK(line_row(fits) < 215 && line_row(too_long) == line_row(fits) + line_step);
}

// A font whose characters are all the same block, 4 wide and 8 high.
static viewer_law::Font block_letters() {
    constexpr uint32_t first_character = 32, characters = 95;
    constexpr size_t rows = 8, bytes_of_glyph = 4 + 4 * rows, glyph = 2 + 4 * characters;
    viewer_law::Font font;
    font.image.assign(glyph + bytes_of_glyph, 0);
    for (uint32_t i = 0; i < characters; ++i) {
        const uint32_t place = static_cast<uint32_t>(glyph);
        std::memcpy(font.image.data() + 2 + 4 * i, &place, sizeof(place));
        font.chars.push_back(first_character + i);
        font.width.push_back(5);
    }
    font.image[glyph] = static_cast<uint8_t>(bytes_of_glyph);
    for (size_t row = 0; row < rows; ++row) font.image[glyph + 4 + 4 * row] = 0xff;
    return font;
}
// An item with a kind of two lines, five lines of words and four values (Excalibur in French): everything stands on the
// card, above the rule over the buttons. An item with fewer words keeps the usual rows.
static void test_values_of_a_wordy_item_find_room() {
    constexpr uint32_t letter = 0xcfe7df, brown_letter = 0x563323;
    constexpr int rule_above_buttons = 181;
    viewer_law::Assets assets;
    assets.font = block_letters();
    viewer_shop::Item item;
    item.ok = true;
    item.effect = 1;
    for (const int stat : {0, 1, 2, 3}) item.stat[static_cast<size_t>(stat)] = 7;
    const auto rows_with_letters = [&](int words_in_text) {
        std::vector<uint32_t> screen(256 * 192, 0x3c5965);
        const auto write_words = [&](int y, int count, int word_width) {
            for (int word = 0; word < count; ++word) {
                for (int row = y; row < y + 8; ++row) {
                    std::fill_n(screen.begin() + row * 256 + 6 + word * (word_width + 5), word_width, letter);
                }
            }
        };
        write_words(118, 3, 60);
        write_words(133, 1, 100);
        write_words(147, std::min(words_in_text, 3), 75);
        write_words(161, std::max(words_in_text - 3, 0), 75);
        Canvas card(384 * 216, 0);
        viewer_clan::Layout hits;
        Painter{card, hits, &assets}.draw_description(screen.data(), item);
        std::vector<int> first_rows;
        bool was_row = false;
        for (int y = 40; y < 216; ++y) {
            const auto row = card.begin() + y * 384;
            const bool is_row = std::count(row + 200, row + 384, brown_letter) > 8;
            if (is_row && !was_row) first_rows.push_back(y);
            was_row = is_row;
        }
        return first_rows;
    };
    const std::vector<int> few_words = rows_with_letters(2);
    const std::vector<int> many_words = rows_with_letters(6);
    CHECK(few_words.size() == 2 + 1 + 1 + 2 && few_words[0] == 65 + 118 - 113);
    CHECK(many_words.size() >= 2 + 1 + 3 + 2);
    CHECK(many_words.back() + 8 < rule_above_buttons);

    // While the page comes in, the words slide from the usual rows to the narrow ones.
    constexpr auto usual = Painter::usual_rows, narrow = Painter::narrow_rows;
    CHECK(Painter::rows_between(narrow, 0).text_y == usual.text_y);
    CHECK(Painter::rows_between(narrow, viewer_prompt::full).text_y == narrow.text_y);
    const int half_way = Painter::rows_between(narrow, viewer_prompt::full / 2).text_y;
    CHECK(half_way < usual.text_y && half_way > narrow.text_y);
}

// Under the jobs table the effect of an item keeps the sign of its element: "[Immunité : * Élément lumière]".
static void test_effect_under_the_jobs_keeps_its_sign() {
    constexpr uint32_t letter = 0xcfe7df, sign_colour = 0x7d00f7;
    std::vector<uint32_t> screen(256 * 192, 0x3c5965);
    for (int y = 133; y < 141; ++y) {
        const auto row = screen.begin() + y * 256;
        std::fill_n(row + 8, 50, letter);
        std::fill_n(row + 62, 10, sign_colour);
        std::fill_n(row + 76, 70, letter);
    }
    Canvas card(384 * 216, 0);
    viewer_clan::Layout hits;
    Painter{card, hits, nullptr}.copy_description_under_jobs(screen.data(), Painter::in_item_list);
    CHECK(std::count(card.begin(), card.end(), sign_colour) == 10 * 8);
}

// The renderer leaves the open Help box out by its window's place and its depth. The pieces are the ones the game laid out
// with the second unit's Help open (polygon list of the spare, Dec 23).
static void test_help_box_is_told_from_the_page() {
    using page_under_help::is_help_piece;
    const page_under_help::Window help{2, 4, 252, 72};
    CHECK(is_help_piece({8, 4, 247, 9}, 5632, help) && is_help_piece({248, 70, 253, 75}, 5632, help)); // the box
    CHECK(is_help_piece({10, 8, 25, 23}, 1536, help) && is_help_piece({245, 56, 260, 71}, 1536, help)); // letters
    CHECK(!is_help_piece({135, 56, 142, 63}, 353792, help)); // the mark of the first slot
    CHECK(!is_help_piece({143, 50, 158, 65}, 343552, help)); // its picture
    CHECK(!is_help_piece({160, 52, 175, 67}, 349696, help)); // a letter of its name
    CHECK(!is_help_piece({20, 100, 35, 115}, 1536, help) && !is_help_piece({8, 80, 247, 120}, 5632, help)); // another window
    CHECK(!is_help_piece({8, 4, 247, 9}, 5632, {})); // Help is closed
}

// The part under the box is drawn again only when one of its pieces, or the texture one of them shows, has changed.
static void test_covered_part_is_drawn_again_after_a_change() {
    namespace under = page_under_help;
    CHECK(under::drawn_part.touches({143, 50, 158, 65}) && under::drawn_part.touches({126, 38, 255, 160})); // slot, panel
    CHECK(!under::drawn_part.touches({80, 85, 95, 100}) && !under::drawn_part.touches({160, 84, 175, 99})); // unit, third slot

    struct Corner {
        int32_t FinalPosition[2] = {160, 52}, FinalColor[3] = {63, 63, 63};
        int16_t TexCoords[2] = {0, 0};
    };
    struct Piece {
        Corner* Vertices[10] = {};
        uint32_t NumVertices = 1;
        int32_t FinalZ[10] = {349696}, FinalW[10] = {4096};
        bool WBuffer = false, Translucent = false;
        uint32_t Attr = 0x001f0080, TexParam = 3u << 26 | 1u << 20 | 1u << 23 | 0x100, TexPalette = 2; // 16x16, 16 colours
    };
    Corner corner;
    Piece piece;
    piece.Vertices[0] = &corner;
    std::vector<uint8_t> texels(under::texture_memory), palettes(under::colour_memory);
    const auto print = [&] {
        under::Fingerprint fingerprint;
        CHECK(under::add_piece(fingerprint, piece, texels.data(), palettes.data()));
        return fingerprint.value;
    };
    const uint64_t before = print();
    const auto is_seen = [&](auto& value) {
        ++value;
        const bool is_other = print() != before;
        --value;
        return is_other && print() == before;
    };
    CHECK(is_seen(corner.FinalPosition[0]) && is_seen(corner.FinalPosition[1]) && is_seen(corner.FinalColor[2]));
    CHECK(is_seen(corner.TexCoords[1]) && is_seen(piece.FinalZ[0]) && is_seen(piece.Attr) && is_seen(piece.TexPalette));
    CHECK(is_seen(texels[0x800]) && is_seen(texels[0x800 + 127]) && is_seen(palettes[32]) && is_seen(palettes[63]));
    CHECK(!is_seen(texels[0x800 + 128]) && !is_seen(palettes[64])); // another piece's

    // 1024x1024 with 16 bits is four times the memory there is. It is read once, from its address round to the same place.
    piece.TexParam = 7u << 26 | 7u << 20 | 7u << 23 | 0x100;
    const uint64_t before_large = print();
    ++texels.back();
    CHECK(print() != before_large);
    --texels.back();

    under::Fingerprint fingerprint;
    piece.TexParam = under::block_format << 26;
    CHECK(!under::add_piece(fingerprint, piece, texels.data(), palettes.data())); // unknown texture: always drawn again
}

static std::vector<uint32_t> page_without_help_box;
static int copy_page_without_help_box(uint32_t* page) {
    if (page_without_help_box.empty()) {
        return 0;
    }
    std::copy(page_without_help_box.begin(), page_without_help_box.end(), page);
    return 1;
}

// The longest item names are 94 columns wide in English, French and Spanish. The game moves its list to the left for them.
// The row is whole in our list, from the cursor to the last column of the name with its dark outline, on a plain row and
// on the highlighted one.
static void check_item_name_in_slots(const viewer_party_equipment::SlotsPlaces& places, int panel_edge, int name_width) {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t letter = 0xcfe7df, outline = 0x1c243c, plain = 0x3c6dd7, highlight = 0x3caee7, cursor = 0x002445;
    const int first_column = panel_edge + 28, last_column = first_column + name_width;
    viewer_law::Assets assets;
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    const viewer_clan::DrawData data{&assets};
    std::vector<uint32_t> lower(256 * 192, plain);
    for (int y = 38; y < 158; ++y) {
        std::fill_n(lower.begin() + y * 256, panel_edge - 1, 0x868e69);
        lower[y * 256 + panel_edge - 1] = 0x0c0c24;
        lower[y * 256 + panel_edge] = 0x34beff;
    }
    int letters_on_ds = 0, outline_on_ds = 0;
    for (const int slot : {0, 1}) {
        const int top = 53 + 16 * slot;
        if (slot == 0) {
            for (int y = top + 2; y < top + 12; ++y) {
                std::fill_n(lower.begin() + y * 256 + panel_edge + 25, 256 - panel_edge - 25, highlight);
            }
        }
        for (int y = top + 4; y < top + 10; ++y) {
            std::fill_n(lower.begin() + y * 256 + panel_edge + 4, 6, cursor);
        }
        for (int y = top + 3; y < top + 11; ++y) {
            for (int x = first_column; x <= last_column; ++x) {
                const bool is_letter = x % 3 == 2 && x < last_column;
                lower[y * 256 + x] = is_letter ? letter : outline;
                ++(is_letter ? letters_on_ds : outline_on_ds);
            }
        }
    }
    gear::State state;
    state.page = gear::Page::slots;
    state.row = 0;
    Canvas card(384 * 216, 0);
    viewer_clan::Layout hits;
    gear::slots(card, hits, data, state, lower.data(), places);
    CHECK(std::count(card.begin(), card.end(), letter) == letters_on_ds);
    CHECK(std::count(card.begin(), card.end(), outline) == outline_on_ds);
    CHECK(std::count(card.begin(), card.end(), cursor) == 2 * 6 * 6);
    CHECK(std::count(card.begin(), card.end(), plain) == 0); // the DS's own ground is not copied into the highlight
}
static void test_longest_item_name_in_slots() {
    namespace gear = viewer_party_equipment;
    // One position now fits every slot, including French and Spanish names.
    check_item_name_in_slots(gear::usual_slots, 132, 80);
    check_item_name_in_slots(gear::usual_slots, 132, 81);
    check_item_name_in_slots(gear::usual_slots, 126, 94);
}
// With Help open, L and R bring another unit, and the page can open with Help on. The first two slots lie under the box
// both times and must be the shown unit's own, never those of the unit before.
static void test_help_stays_open_for_another_unit() {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t letters = 0xcfe7df, help_ground = 0x247d86, slot_ground = 0x3c6dd7;
    std::vector<uint8_t> ram(viewer_shop::ram_size, 0);
    const auto word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, 4);
    };
    put_slots_page_with_help(ram);
    word(0x02038000 + 0xa4, 0);

    viewer_law::Assets assets;
    assets.font.chars.push_back(' ');
    assets.font.image.assign(12, 0);
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    viewer_fitting_room::Tracker unit;
    unit.unit_menu = unit.unit.ok = unit.unit.roster = true;
    std::strcpy(unit.name, "A");
    std::strcpy(unit.job_name, "B");

    const std::vector<uint32_t> upper(256 * 192, 0x00598a), wide(342 * 192, 0x304050);
    std::vector<uint32_t> lower;
    const auto fill = [](std::vector<uint32_t>& screen, int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = y; row < y + rows; ++row) {
            std::fill_n(screen.begin() + row * 256 + x, columns, colour);
        }
    };
    const auto show_unit = [&](uint32_t record, uint32_t item_colour) {
        unit.unit.record = record;
        page_without_help_box.assign(256 * 192, 0x4d4934);
        fill(page_without_help_box, 129, 38, 127, 120, slot_ground);
        for (const int y : {53, 69, 85}) {
            fill(page_without_help_box, 143, y + 2, 12, 10, item_colour);
        }
        lower = page_without_help_box;
        fill(lower, 2, 4, 252, 72, help_ground);
        fill(lower, 10, 11, 60, 10, letters);
    };
    gear::View view;
    const auto update = [&] {
        view.update(upper.data(), lower.data(), wide.data(), 342, unit, assets, {}, ram.data());
    };
    const auto pixels_of = [&](uint32_t colour) { return std::count(view.canvas.begin(), view.canvas.end(), colour); };
    constexpr uint32_t first_unit = 0xff2010, second_unit = 0x10ff20;
    constexpr int three_items = 3 * 12 * 10;
    view.under_help.source = copy_page_without_help_box;

    show_unit(0x02120000, first_unit); // the page opens with Help on
    update();
    CHECK(view.visible && !view.native_pair && pixels_of(first_unit) == three_items);
    CHECK(view.wants_page_under_help({ram.data()}));

    // A good background alone cannot end the wait. A blank, unreadable
    // Help box must eventually yield to both original screens.
    const auto first_card = view.canvas;
    page_without_help_box[78 * 256 + 200] ^= 0x010101;
    update();
    CHECK(view.visible && view.hits.pieces.empty());
    show_unit(0x02120000, first_unit);
    fill(lower, 10, 11, 60, 10, help_ground);
    for (int i = 1; i < gear::View::max_switch; ++i) {
        update();
        CHECK(view.visible && !view.native_pair && view.hits.pieces.empty() && view.canvas == first_card);
    }
    update();
    CHECK(!view.visible && view.native_pair && view.hits.pieces.empty());
    update();
    CHECK(!view.visible && view.native_pair);
    show_unit(0x02120000, first_unit);
    update();
    CHECK(view.visible && !view.native_pair && view.drawn_slot_help && !view.hits.pieces.empty());

    show_unit(0x02120238, second_unit); // R
    page_without_help_box[100 * 256 + 150] = first_unit; // the second drawing is only of use where the box is
    update();
    CHECK(view.visible && pixels_of(second_unit) == three_items && pixels_of(first_unit) == 0);

    // A picture of another moment is not used: the card waits, and only then both DS screens are shown.
    page_without_help_box[78 * 256 + 200] ^= 0x010101;
    for (int i = 0; i < gear::View::max_switch; ++i) {
        update();
        CHECK(view.visible && !view.native_pair && view.hits.pieces.empty() && pixels_of(second_unit) == three_items);
    }
    update();
    CHECK(!view.visible && view.native_pair);
    update();
    CHECK(!view.visible && view.native_pair); // Still waiting in the same visit.
    show_unit(0x02120238, second_unit);
    update();
    CHECK(view.visible && !view.native_pair && pixels_of(second_unit) == three_items);

    // Load another unit with Help open. Its first picture without the box is not ready yet.
    page_without_help_box[78 * 256 + 200] ^= 0x010101;
    for (int i = 0; i < gear::View::max_switch; ++i) {
        update();
    }
    CHECK(view.visible && !view.native_pair);
    view.leave();
    show_unit(0x02120000, first_unit);
    page_without_help_box[78 * 256 + 200] ^= 0x010101;
    update();
    CHECK(!view.visible && !view.native_pair && view.holding_parent && view.hits.pieces.empty());
    show_unit(0x02120000, first_unit);
    update();
    CHECK(view.visible && !view.native_pair && pixels_of(first_unit) == three_items && pixels_of(second_unit) == 0);
    // A switch with unreadable Help must also land on both screens,
    // without a one-frame gap when the previous unit's card expires.
    show_unit(0x02120238, second_unit);
    fill(lower, 10, 11, 60, 10, help_ground);
    for (int i = 0; i < gear::View::max_switch; ++i) {
        update();
        CHECK(view.visible && !view.native_pair && view.hits.pieces.empty());
    }
    update();
    CHECK(!view.visible && view.native_pair);
    show_unit(0x02120238, second_unit);
    update();
    CHECK(view.visible && !view.native_pair && pixels_of(second_unit) == three_items && pixels_of(first_unit) == 0);
    page_without_help_box.clear();
}
// Change Equipment after visits to the menu's other pages, with the list of open widgets as recorded on the spare
// (Dec 22): 9 and 13 entries on a first visit, 10 and 14 after Sort Units, one more once an item's abilities were
// looked at, others again after Set Abilities and Change Jobs. The same page every time, and never the Item List's.
static void test_equipment_after_other_pages(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram;
    auto word=[&](uint32_t a,uint32_t v){std::memcpy(ram.data()+a-viewer_shop::ram_base,&v,4);};
    struct Open {uint32_t type,number;unsigned flags;int length;bool focus;};
    constexpr uint32_t slots=0x021367e4,line=0x020deb14,sorting=0x02133aa8,jobs=0x0213c79c,info=0x021385e8,items=0x02139d68,
                       choices=0x0213b864,text=0x0213ae54;
    // The Unit Menu's window with its five commands, waiting beyond the edge as recorded.
    constexpr uint32_t change_equipment = 0;
    constexpr uint32_t set_abilities = 1;
    uint32_t chosen_command = change_equipment;
    const auto put_waiting_menu = [&](uint32_t window) {
        constexpr uint32_t command_text = 0x02042000;
        constexpr uint32_t enabled_ink = 0x7fff;
        word(window + 0x10, 72u << 16 | 256);
        word(window + 0x14, 100u << 16 | 100);
        word(window + 0x270, 0x600);
        word(window + 0x68c, 0x0505 | chosen_command << 16);
        word(window + 0x69c, 0x00050003);
        word(window + 0x6a0, 0x00070006);
        word(window + 0x6a4, 8);
        for (uint32_t command = 0; command < 5; ++command) {
            const uint32_t text_line = 0x02041000 + 0x200 * command;
            word(window + 0x274 + 4 * command, text_line);
            word(text_line + 0x11c, command_text);
            word(text_line + 0x120, window);
            word(text_line + 0x124, enabled_ink);
        }
    };
    auto put=[&](uint32_t step,uint32_t page_line,std::initializer_list<Open> pages){
        ram.assign(viewer_shop::ram_size,0);
        uint32_t n=0;
        auto add=[&](Open o){
            const uint32_t object=0x02030000+0x100*n,list=0x02034000+0x100*n;
            word(0x02130fc8+4*n++,object);word(object,o.type);word(object+0x78,o.flags);
            if(o.type==line)word(object+0x7c,o.number);
            if(!o.length)return;
            word(object+8,list);word(list,0x020b31e8);word(list+0x9c,static_cast<uint32_t>(o.length));word(list+0xc4,o.focus?0x10:0);
        };
        for(uint32_t t:{0x020dd464u,0x020de3a4u,0x020def9cu,0x02132fc0u,0x020ddc10u})add({t,0,7,0,false});
        add({line,page_line,7,0,false});add({line,0x26,3,0,false});
        for(const auto& p:pages)add(p);
        set_open_part_count(word,n);word(0x021326d4,step);
        word(0x021299ec,0x02040000);link_menu(ram);
        word(0x02040000, 0x02040100);
        put_waiting_menu(0x02040100);
    };
    auto read=[&]{return gear::read({ram.data()});};
    auto owner=[&]{return menu_owner(ram.data());};
    const Open worn{slots,0,7,6,true},waiting{slots,0,3,6,false},side{line,0x22,7,0,false},four{slots,0,3,4,false},
               sorted{sorting,0,3,14,false},job{jobs,0,3,10,false},sets{choices,0,3,24,false},shown{info,0,7,2,true},looked{info,0,3,2,false},
               keys{line,0x49,7,0,false},t1{text,0,7,0,false},up{items,0,7,11,true},left{items,0,3,11,false};
    // The slots page.
    put(2,0x20,{worn,side});CHECK(read().page==gear::Page::slots && read().interactive && owner()==Owner::equipment);      // 9
    put(2,0x20,{sorted,worn,side});CHECK(read().page==gear::Page::slots && read().interactive && owner()==Owner::equipment); // 10
    put(2,0x20,{sorted,worn,side,left,keys,t1,t1,looked});                                                                 // 15
    CHECK(read().page==gear::Page::slots && read().interactive && owner()==Owner::equipment);
    put(2,0x20,{four,side,worn});CHECK(read().page==gear::Page::slots && read().interactive);                              // Set Abilities first
    put(2,0x20,{waiting,side,left,keys,t1,t1,four,sets,job});CHECK(read().page==gear::Page::slots && read().closing);      // greyed on the way
    // Left behind, the inventory need not hold a list any more.
    put(2,0x20,{worn,side,{items,0,3,0,false},keys,t1,t1});CHECK(read().page==gear::Page::slots && read().interactive);
    // The inventory.
    for(int i=0;i<4;++i){                                                                                                  // 13, 14, 14, 15
        if(i==0)put(1,0x20,{waiting,side,up,keys,t1,t1});
        if(i==1)put(1,0x20,{sorted,waiting,side,up,keys,t1,t1});
        if(i==2)put(1,0x20,{waiting,side,up,keys,t1,t1,looked});
        if(i==3)put(1,0x20,{sorted,waiting,side,up,keys,t1,t1,looked});
        CHECK(read().page==gear::Page::inventory && read().interactive && read().length==11 && owner()==Owner::equipment);
    }
    put(1,0x20,{four,side,waiting,up,keys,t1,t1});CHECK(read().page==gear::Page::inventory && read().interactive && owner()==Owner::equipment);
    // R: the item's abilities, also in the pictures where the step is 0 and between the two pages.
    for(uint32_t step:{1u,0u}){
        put(step,0x20,{sorted,waiting,side,left,keys,t1,t1,shown});
        CHECK(read().page==gear::Page::info && !read().refused && owner()==Owner::equipment);
    }
    put(1,0x20,{waiting,side,left,keys,t1,t1});
    CHECK(read().page==gear::Page::inventory && read().closing && !read().interactive && owner()==Owner::equipment);
    // B on the inventory after a visit to Set Abilities (4324-4344): the step is 0 and the four slots of that page are
    // still in the list, idle. The screen is Change Equipment's all the way back to its slots, and nobody else's.
    for(unsigned flags:{0x107u,3u}){
        put(0,0x20,{four,side,waiting,{items,0,flags,11,false},keys,t1,t1});
        CHECK(read().page!=gear::Page::none && !read().interactive && gear::has_screen({ram.data()}));
    }
    // Back from the slots to the Unit Menu, after Set Abilities: the same lists, and the page stays until the menu comes.
    put(0, 0x20, {waiting, side, left, keys, t1, t1, four, sets});
    CHECK(read().rebuild && gear::has_screen({ram.data()}));
    // The same lists while Set Abilities opens its list of sets or closes: nothing of Change Equipment takes that screen.
    chosen_command = set_abilities;
    put(0, 0x20, {waiting, side, left, keys, t1, t1, four, sets});
    CHECK(read().page == gear::Page::none && !read().refused && !gear::has_screen({ram.data()}));
    chosen_command = change_equipment;
    put(2,0x20,{four,side,{slots,0,0x107,6,false},left,keys,t1,t1});CHECK(gear::has_screen({ram.data()}));
    put(0,0x20,{waiting,side,left,keys,t1,t1,{slots,0,7,4,true}});CHECK(!gear::has_screen({ram.data()}));   // Set Abilities
    put(0,0x23,{four,side,waiting,left,keys,t1,t1});CHECK(!gear::has_screen({ram.data()}));                 // the Unit Menu
    // A widget that belongs to none of the menu's pages: not taken for the page it knows, and both screens are asked for.
    const Open other{0x02107e68,0,3,5,false};
    put(2,0x20,{worn,side,other});CHECK(read().page==gear::Page::none && read().refused && owner()==Owner::equipment);
    put(1,0x20,{waiting,side,up,keys,t1,t1,other});CHECK(read().page==gear::Page::none && read().refused && owner()==Owner::equipment);
    // Another page is up: Set Abilities, Change Jobs (step 3, also under its question), Sort Units, the menu itself.
    put(0,0x20,{waiting,side,left,keys,t1,t1,{slots,0,7,4,true}});CHECK(read().page==gear::Page::none && !read().refused && owner()!=Owner::item_list);
    put(3,0x20,{waiting,side,left,keys,t1,t1,four,sets,{jobs,0,7,10,true}});CHECK(read().page==gear::Page::none && !read().refused);
    put(3,0x20,{waiting,side,left,keys,t1,t1,four,sets,job});CHECK(read().page==gear::Page::none && !read().refused);
    put(0,0x23,{waiting,side,{sorting,0,7,14,true}});CHECK(read().page==gear::Page::none && !read().refused && owner()==Owner::roster);
    // Back at the menu nothing of the inventory is on the screen; X opens the same list as the Item List.
    put(0,0x23,{four,side,waiting,left,keys,t1,t1});CHECK(read().page==gear::Page::none && !read().refused && owner()==Owner::roster);
    put(0,0x23,{four,side,waiting,up,keys,t1,t1});CHECK(read().page==gear::Page::none && owner()==Owner::item_list);

    // The view: both screens for the item's abilities and for what it does not know; nothing of them stays afterwards.
    std::vector<uint32_t> upper(256*192,0x102030),lower(256*192,0x203040),wide(384*192,0x304050);
    viewer_fitting_room::Tracker t;viewer_law::Assets assets;viewer_shop::IconMemory icons;
    gear::View view;
    auto go=[&]{view.update(upper.data(),lower.data(),wide.data(),384,t,assets,icons,ram.data());};
    view.visible=true;view.drawn=gear::View::slots_card;view.canvas.assign(384*216,0x445566);view.hits.map({1,1,8,8},1,1);
    // The slots card waits while the inventory slides in, and is still the slots card for the window's dissolve.
    put(1,0x20,{waiting,side,{items,0,0x107,11,false},keys,t1,t1});go();
    CHECK(view.visible && view.seen==gear::Page::inventory && view.layout_id()==gear::View::slots_card);
    // Another unit by L or R: its card is not there yet, the old one keeps its number.
    view.unit_record=0x02120000;t.unit.ok=true;t.unit.record=0x02120238;
    put(2,0x20,{{slots,0,7,6,false},side});go();CHECK(view.visible && view.since_switch>=0 && view.layout_id()==gear::View::slots_card);
    t.unit={};view.since_switch=-1;
    put(1,0x20,{waiting,side,left,keys,t1,t1});go();CHECK(view.visible && view.hits.pieces.empty());          // on the way: the card waits
    // R: the card waits for the item's page (test_item_page), and what is never readable is shown on both screens.
    put(1,0x20,{waiting,side,left,keys,t1,t1,shown});
    for(int i=0;i<gear::View::max_item_wait;++i){go();CHECK(view.visible && !view.native_pair && view.hits.pieces.empty());}
    go();CHECK(!view.visible && view.native_pair && view.hits.pieces.empty());
    put(1,0x20,{waiting,side,left,keys,t1,t1,looked});go();CHECK(view.native_pair && !view.holding_parent);    // on the way back
    put(2,0x20,{worn,side,other});go();CHECK(!view.visible && view.native_pair);                              // both are up already
    put(0,0x23,{waiting,side});go();CHECK(!view.visible && !view.native_pair);
    // On the way in the slots are in the list one picture before they have rows (3808, 4072): no flash of both screens,
    // with or without a card in view. What stays unknown is shown whole after four pictures.
    const Open empty{slots,0,0x107,0,false};
    put(2,0x20,{empty,side});CHECK(read().refused);go();CHECK(!view.visible && !view.native_pair);
    put(2,0x20,{waiting,side});go();CHECK(!view.native_pair);
    view.visible=true;view.hits.map({1,1,8,8},1,1);
    put(2,0x20,{empty,side});go();CHECK(view.visible && !view.native_pair && view.hits.pieces.empty());
    put(2,0x20,{waiting,side});go();CHECK(view.unknown==0 && !view.native_pair);
    view.visible=true;put(2,0x20,{worn,side,other});
    for(int i=0;i<4;++i){go();CHECK(view.visible && !view.native_pair);}
    go();CHECK(!view.visible && view.native_pair && !view.layout_id());go();CHECK(!view.visible && view.native_pair);
    // The wait begins again after a page it can read, and never keeps the card over another page.
    put(2,0x20,{waiting,side});go();CHECK(view.unknown==0);
    for(int page=0;page<3;++page){
        put(0,0x23,{waiting,side});go();
        view.visible=true;put(2,0x20,{worn,side,other});
        for(int i=0;i<4;++i){go();CHECK(view.visible && !view.native_pair);}
        if(page==0)put(2,0x20,{waiting,side});                               // Equipment itself, readable again
        if(page==1)put(0,0x23,{waiting,side,other});                         // the Unit Menu
        if(page==2)put(0,0x20,{waiting,side,{slots,0,7,4,true},other});      // Set Abilities
        go();CHECK(view.unknown==0 && !view.native_pair && (page==0 || !view.visible));
    }
    put(0,0x23,{waiting,side,left,keys,t1,t1,looked});go();CHECK(!view.visible && !view.native_pair);
}
// L on an item: the jobs that can equip it. The gap behind a highlighted job is dark, behind any other lighter: the page
// is there whatever the number of highlighted jobs, at full light and fading.
static void test_job_page_of_common_items(){
    for(int step:{1,2,5,60})for(int light:{251,120}){
        Canvas page(ds_pixels);
        auto shade=[&](uint32_t c){uint32_t v=0;for(int s:{0,8,16})v|=((c>>s&255)*light+125)/251<<s;return v;};
        std::fill(page.begin(),page.end(),shade(0x001841));
        for(int row=0,n=0;row<14;++row)for(int col=0;col<4;++col,++n){
            const bool on=n%step==0;
            for(int y=0;y<11;++y)for(int x=0;x<63+!on;++x)page[(6+12*row+y)*256+64*col+x]=x==63?shade(0x184159):shade(on?0xd35138:0x185965);
        }
        for(int y=177;y<189;++y)for(int x=30;x<226;x+=2)page[y*256+x]=shade(0xfbdb79);
        const auto palette=job_palette(page.data());
        CHECK(palette.light && std::abs(palette.light-light)<=1);
    }
    Canvas plain(ds_pixels,0x001841);                                   // the dark ground and its caption alone are not the page
    CHECK(!job_palette(plain.data()).light);
}
// On our pages the rows of the table stand closer together. An accent (its highest pixel is a line over the row) is there
// all the same, on brown where the job is marked, and the row above keeps its tails.
static void test_job_table_keeps_accents() {
    namespace table = viewer_jobs_table;
    constexpr uint32_t paper = 0xe8cc90, brown = 0xae593a, letter = 0x674b36, marked_letter = 0xffe8ac;
    constexpr int left = 100, top = 40, accent_x = 21, tail_x = 9;
    const auto draw = [&](int marked_row) {
        Canvas upper(ds_pixels, table::ds::ground), page(384 * 216, paper);
        for (int row = 0; row < table::rows; ++row) {
            const int y = table::ds::first_row_y + row * table::ds::row_step;
            const bool is_marked = row == marked_row;
            for (int line = -2; line < 9; ++line) {
                std::fill_n(upper.begin() + (y + line) * 256, 256, is_marked ? table::ds::marked_job_ground : 0x185161u);
            }
            const uint32_t ink = is_marked ? table::ds::marked_job : table::ds::job;
            upper[(y - 1) * 256 + accent_x] = ink;
            upper[(y + 7) * 256 + tail_x] = ink;
        }
        for (int y = 177; y < 189; ++y) {
            for (int x = 30; x < 226; x += 2) {
                upper[y * 256 + x] = table::ds::marked_job;
            }
        }
        for (const int x : {63, 127, 191}) {
            for (int y = 0; y < 174; ++y) {
                upper[y * 256 + x] = table::ds::line;
            }
        }
        table::draw(page, upper.data(), left, top);
        return page;
    };
    constexpr int marked_row = 7;
    const Canvas page = draw(marked_row);
    for (int row = 0; row < table::rows; ++row) {
        const int y = top + row * table::row_height;
        const uint32_t ink = row == marked_row ? marked_letter : letter;
        CHECK(page[(y - 1) * width + left + accent_x] == ink);
        CHECK(page[(y + 7) * width + left + tail_x] == ink);
        const bool is_on_brown = row == marked_row || row == marked_row + 1; // the last line of the marked row
        CHECK(page[(y - 1) * width + left + accent_x + 1] == (is_on_brown ? brown : paper));
    }
}

// The list beside it: names in white or grey over a see-through panel whose blue changes a little from row to row
// (0x3861BA in the first rows, 0x3461BA in the last). A name is as wide as its letters, whatever lies behind it.
static void test_job_page_item_names(){
    namespace gear=viewer_party_equipment;
    Canvas upper(256*192,0x001841),lower(256*192,0x3861ba),out;
    for(int row=0,n=0;row<14;++row)for(int col=0;col<4;++col,++n)
        for(int y=0;y<11;++y)for(int x=0;x<63+(n%2);++x)upper[(6+12*row+y)*256+64*col+x]=x==63?0x184159:n%2?0x185965:0xd35138;
    for(int y=177;y<189;++y)for(int x=30;x<226;x+=2)upper[y*256+x]=0xfbdb79;
    auto fill=[&](Rect r,uint32_t p){for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)lower[y*256+x]=p;};
    for(const Rect r:{Rect{35,28,20,6},{153,28,39,6},{200,28,19,6}})fill(r,0x45c7df);   // ITEM, EQUIPPED, HELD
    for(int i=0;i<4;++i){
        const int sy=38+18*i;
        fill({16,sy,216,18},i==3?0x3461bau:0x3865bau);
        fill({21,sy+4,7,7},0x003051);fill({32,sy+1,13,14},0xa68a45);                    // the mark and the icon
        fill({47,sy+3,47,10},i?0x65716d:0xcfe7df);                                     // white for the first item only
        fill({178,sy+3,6,10},i?0x657979:0xcff7f7);fill({212,sy+3,6,10},i?0x657979:0xcff7f7);
    }
    fill({0,113,256,79},0x3c5965);fill({6,117,50,12},0xcfe7df);                          // the description
    gear::State s;s.page=gear::Page::inventory;s.interactive=true;s.length=12;s.first=8;s.row=11;
    viewer_clan::Layout hits;
    CHECK(gear::draw_jobs(out,hits,s,upper.data(),lower.data(),lower.data(),256));
    // Mark, icon and name keep their distances; nothing of the panel comes with them.
    for(int i=0;i<4;++i){
        const int y=40+27*i+3;
        CHECK(out[(y+2)*width+6]==0x003051 && out[y*width+17]==0xa68a45);
        CHECK(out[y*width+32]==(i?0x65716du:0xcfe7dfu) && out[y*width+78]==(i?0x65716du:0xcfe7dfu));
        for(int x:{14,31,79,90})CHECK(out[y*width+x]!=0x3461ba && out[y*width+x]!=0x3865ba);
    }
    const auto description_ink = [&] { return std::count(out.begin() + 152 * width, out.begin() + 197 * width, 0xcfe7dfu); };
    CHECK(description_ink() == 50 * 12);

    // French and Spanish: the text box begins two rows lower, and an accent stands over the first line of its row.
    constexpr uint32_t floor = 0x828e69, border = 0x140c0c, job = 0x41829a;
    constexpr int accent_row = 7, accent_x = 21;
    fill({0, 113, 256, 2}, floor);
    fill({0, 115, 256, 1}, border);
    upper[(6 + 12 * accent_row - 1) * 256 + accent_x] = job;
    std::fill(out.begin(), out.end(), 0);
    CHECK(gear::draw_jobs(out, hits, s, upper.data(), lower.data(), lower.data(), 256));
    CHECK(description_ink() == 50 * 12);
    CHECK(out[(28 + 8 * accent_row - 1) * width + 123 + accent_x] == job);
}
// The description under the table of jobs. Pieces of one row stand on one line although an accent makes a piece begin
// higher, and three lines find room although French writes accents on capital letters.
static void test_job_page_description() {
    namespace page = viewer_party_equipment::eligibility;
    constexpr uint32_t panel = 0x3c5965, stroke = 0xcfe7df, outline = 0x1c243c;
    constexpr int foot = 11, end_row = 196; // of a letter's cell, and of the box
    const viewer_law::Font font = outlined_letters();
    struct Text {
        int y;
        const char* words;
    };
    const auto place = [&](const std::vector<Text>& texts, std::array<page::Line, 5>& lines) {
        Canvas lower(ds_pixels, panel);
        for (const auto& text : texts) {
            for (const int level : {1, 3}) {
                int x = 9;
                for (const char* letter = text.words; *letter; ++letter) {
                    const int glyph = font.index(viewer_law::codepoint(static_cast<unsigned char>(*letter)));
                    for (int i = 0; i < 16 * 16; ++i) {
                        if (font.level(glyph, i % 16, i / 16) == level) {
                            lower[(text.y + i / 16) * 256 + x + i % 16] = level == 3 ? stroke : outline;
                        }
                    }
                    x += font.advance(glyph);
                }
            }
        }
        int count = 0;
        CHECK(page::notes(lower.data(), lines, count));
        CHECK(count == static_cast<int>(texts.size()));
        for (int i = 0; i < count; ++i) {
            CHECK(lines[i].y + lines[i].src.h <= end_row);
        }
    };
    const auto foot_of = [&](const Text& text, const page::Line& line) { return line.y + text.y + foot - line.src.y; };

    std::array<page::Line, 5> lines{};
    const std::vector<Text> spanish = {
        {116, "Bast\xF3n"}, {131, "Anula Condena."}, {145, "Pr\xEDstino bast\xF3n de mago de"}, {159, "alto rango."}};
    place(spanish, lines);
    CHECK(foot_of(spanish[1], lines[1]) == foot_of(spanish[2], lines[2]));
    CHECK(foot_of(spanish[1], lines[1]) == foot_of(spanish[3], lines[3]));
    CHECK(lines[1].x < lines[2].x && lines[2].x < lines[3].x);

    const std::vector<Text> french = {{116, "\xC9p\xE9" "e noble"},
                                      {132, "Gu\xE9rit de l'alt\xE9ration Glas au toucher par magie"},
                                      {146, "Ce b\xE9ton semblable a b\xE9n\xE9" "fici\xE9 des sortil\xE9ges"}};
    place(french, lines);
    CHECK(foot_of(french[0], lines[0]) < foot_of(french[1], lines[1]));
    CHECK(foot_of(french[1], lines[1]) < foot_of(french[2], lines[2]));
}
// The Help box over the item's page covers rows of the unit's two lists. Above the box everything stays as it was but
// for the tops of the covered icons. Here every icon is a full square in the one colour of its palette.
static void test_item_page_help() {
    namespace page = viewer_party_equipment::item_page;
    namespace shared = page::shared;
    namespace shop = viewer_shop;
    viewer_law::Assets assets;
    assets.page_art.tiles.assign(static_cast<size_t>(shop::page_art_tiles * shop::page_art_tile_bytes), 0x11);
    for (size_t i = 0; i < assets.page_art.rgb.size(); ++i) {
        assets.page_art.rgb[i] = 0x100000 + static_cast<uint32_t>(i / 16);
    }
    const viewer_clan::DrawData data{&assets};
    const auto places = shared::places(data, viewer_jobs_cards::stat_words(data), page::change_room);
    const viewer_jobs_cards::accept::Sheet unit;
    const viewer_monument::Layouts monument;
    const shop::IconMemory icons;
    const viewer_fitting_room::Tracker tracker;
    const page::Unit shown{tracker, icons, monument, dev_game_language::Language::english, 0};
    const std::vector<uint32_t> screen(256 * 192, 0);

    std::vector<uint32_t> open_page(static_cast<size_t>(width * viewer_clan::height), 0x445566);
    shared::up::gear(open_page, data, unit, screen.data(), icons, places.gear, 1, true, nullptr, shared::pitch);
    shared::up::skills(open_page, data, unit, places.skills, 1, true, shared::pitch);
    auto with_help = open_page;
    page::help(with_help, screen.data(), screen.data(), {4, 6, 248, 38}, data, shown, false);

    constexpr int box_top = 68; // the third row of each list and those below it are covered
    constexpr int icon_width = 16;
    const int gear_icon = shared::up::slot_at(places.gear, 0, 6, 1, shared::pitch).icon_x;
    const int skill_icon = shared::up::slot_at(places.skills, 0, 4, 1, shared::pitch).icon_x;
    const auto pixel = [](const std::vector<uint32_t>& card, int x, int y) {
        return card[static_cast<size_t>(y * width + x)];
    };
    CHECK(pixel(with_help, 300, box_top) == 0x123449);
    // The box begins where the yellow marks of the slots do, so nothing of the unit's values is covered.
    const int mark_x = page::slot_mark_place(places.gear, 0).x;
    CHECK(pixel(with_help, mark_x, box_top + 5) == 0x123449);
    CHECK(pixel(with_help, mark_x - 1, box_top + 5) == pixel(open_page, mark_x - 1, box_top + 5));
    CHECK(!page::is_slot_covered(places, 1, 38) && page::is_slot_covered(places, 2, 38)); // the third slot's mark goes
    CHECK(!page::is_slot_covered(places, 4, 0));                                          // no Help
    for (int y = 0; y < box_top; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool is_icon = (x >= gear_icon && x < gear_icon + icon_width) ||
                                 (x >= skill_icon && x < skill_icon + icon_width);
            CHECK(is_icon || pixel(with_help, x, y) == pixel(open_page, x, y));
        }
    }
    const uint32_t action_colour = assets.page_art.rgb[static_cast<size_t>(shop::sprite_tag_a.pal * 16 + 1)];
    CHECK(pixel(with_help, skill_icon + 5, box_top - 2) == action_colour);
    CHECK(pixel(with_help, skill_icon + 5, box_top - 1) == action_colour);
}
// R on an item of the inventory, and L there, with the places and colours of the recorded page (Dec 22: 18 pictures each
// in English, Spanish and French).
// Help on the item page covers rows of EQUIPMENT and ABILITIES completely: above the box stands exactly what the two
// lists show without the covered rows, neither the top of an icon nor of a tall letter, and nothing beside the lists.
static void test_item_page_help_covers_whole_rows() {
    namespace gear = viewer_party_equipment;
    namespace pages = viewer_ability_cards::pages;
    constexpr int box_top = 54, box_height = 52, rows_shown = 1;
    viewer_law::Assets assets;
    assets.font.chars = {'W'};
    assets.font.width = {12};
    assets.font.image = {1, 0, 6, 0, 0, 0, 24, 0x20, 0, 0}; // one letter, all ink, from the second row of its cell on
    assets.font.image.resize(30, 0xff);
    assets.page_art.tiles.assign(static_cast<size_t>(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes), 0x11);
    const viewer_clan::DrawData data{&assets};

    viewer_fitting_room::Tracker unit;
    unit.unit.ok = true;
    for (size_t i = 0; i < unit.equipment.size(); ++i) {
        unit.unit.equipment[i] = unit.equipment[i].id = static_cast<int>(i) + 1;
        unit.equipment[i].ok = true;
        std::strcpy(unit.equipment[i].name, "WWW");
    }
    const std::vector<uint32_t> upper(256 * 192, 0), lower(256 * 192, 0x247d86);
    const viewer_shop::IconMemory icons;
    const viewer_monument::Layouts monument;
    const auto sheet = viewer_jobs_cards::accept::from_tracker(unit, upper.data());
    const auto places = pages::places(data, viewer_jobs_cards::stat_words(data), gear::item_page::change_room);
    const auto draw_lists = [&](int gear_rows, int skill_rows) {
        Canvas card(384 * 216, 0x304050);
        pages::up::gear(card, data, sheet, upper.data(), icons, places.gear, 1, true, nullptr, pages::pitch, false,
                        gear_rows);
        pages::up::skills(card, data, sheet, places.skills, 1, true, pages::pitch, false, skill_rows);
        return card;
    };
    const Canvas expected = draw_lists(rows_shown, rows_shown);
    Canvas card = draw_lists(viewer_fitting_room::equipment_slots, 4);
    const gear::item_page::Unit who{unit, icons, monument, {}, 0};
    gear::item_page::help(card, upper.data(), lower.data(), {4, 6, 248, box_height}, data, who, false);

    CHECK(card[static_cast<size_t>(box_top * 384 + 300)] == 0x123449);
    for (int i = 0; i < box_top * 384; ++i) {
        CHECK(card[static_cast<size_t>(i)] == expected[static_cast<size_t>(i)]);
    }
}
static void test_item_page(){
    namespace gear=viewer_party_equipment;
    namespace page=gear::item_page;
    using View=gear::View;
    constexpr uint32_t master=0xef9e14,plate=0x2434d7,letter=0xcfe7df,plus=0x28d3e3,minus=0xeb8271,mark_yellow=0xfbf300;
    std::vector<uint8_t> ram(viewer_shop::ram_size,0);
    auto word=[&](uint32_t a,uint32_t v){std::memcpy(ram.data()+a-viewer_shop::ram_base,&v,4);};
    auto half=[&](uint32_t a,uint16_t v){std::memcpy(ram.data()+a-viewer_shop::ram_base,&v,2);};
    auto speak=[&](uint8_t v){ram[dev_game_language::language_addr-viewer_shop::ram_base]=v;};
    uint32_t n=0;
    auto widget=[&](uint32_t type,uint32_t flags,int count,int row,uint32_t line=0){
        const uint32_t object=0x02030000+0x400*n,list=0x02038000+0x100*n;
        word(0x02130fc8+4*n++,object);word(object,type);word(object+0x78,flags);
        if(line)word(object+0x7c,line);
        if(count<0)return;
        word(object+8,list);word(list,0x020b31e8);half(list+0x98,3);half(list+0x9c,uint16_t(count));half(list+0x9e,1);
        half(list+0xa0,uint16_t(count));half(list+0xa4,uint16_t(row));word(list+0xc4,flags==7?0x10:0);
    };
    enum class Up {inventory,item};
    auto open=[&](Up up,int count,int row){
        const uint8_t tongue=ram[dev_game_language::language_addr-viewer_shop::ram_base];
        ram.assign(viewer_shop::ram_size,0);n=0;speak(tongue);
        for(uint32_t t:{0x020dd464u,0x020de3a4u,0x020def9cu,0x02132fc0u,0x020ddc10u})widget(t,7,-1,0);
        widget(0x020deb14,7,-1,0,0x20);widget(0x020deb14,3,-1,0,0x26);
        widget(0x021367e4,3,6,1);widget(0x020deb14,7,-1,0,0x22);
        widget(0x02139d68,up==Up::inventory?7:3,11,0);widget(0x020deb14,7,-1,0,0x49);widget(0x0213ae54,7,-1,0);widget(0x0213ae54,7,-1,0);
        if(up==Up::item)widget(0x021385e8,7,count,row);
        set_open_part_count(word,n);word(0x021326d4,1);word(0x021299ec,0x02040000);link_menu(ram);
    };
    std::vector<uint32_t> upper(256*192),lower(256*192),wide(384*192,0x304050);
    auto fill=[&](std::vector<uint32_t>& s,Rect r,uint32_t p){for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)s[size_t(y*256+x)]=p;};
    auto unit_above=[&]{
        fill(upper,{0,0,256,192},0x00598a);fill(upper,{138,0,118,94},0x3071db);fill(upper,{138,95,118,90},0x08b2b2);upper[130*256+136]=0x08b2b2;
        fill(upper,{99,134,22,10},minus);fill(upper,{106,147,15,10},plus);                 // Attack -12, Defense +5
        for(int j=0;j<14;++j)fill(upper,{128,33+j,3+2*std::min(j,13-j),1},mark_yellow);    // the second slot is being changed
    };
    auto jobs_above=[&]{
        fill(upper,{0,0,256,192},0x001841);
        for(int row=0;row<14;++row)for(int col=0;col<4;++col)for(int y=0;y<11;++y)for(int x=0;x<64;++x)
            upper[size_t((6+12*row+y)*256+64*col+x)]=x==63?0x184159:0x185965;
        for(int y=177;y<189;++y)for(int x=30;x<226;x+=2)upper[size_t(y*256+x)]=0xfbdb79;
    };
    constexpr uint32_t name_ink = 0xd5eaee;
    constexpr int name_width = 94; // the widest item beside the jobs grid
    auto panel=[&](int count,int row){ // the first ability is mastered, the others have AP to earn
        fill(lower,{0,0,256,192},0xa29a6d);
        fill(lower,{103,23,1,153},0x0c0c24);fill(lower,{104,23,1,152},0x34beff);fill(lower,{105,24,151,150},0x3c6dd7);
        fill(lower,{112,53,1,118},0x143c75);fill(lower,{113,53,143,118},0x2496a6);
        fill(lower,{105,174,151,1},0x1c3c96);fill(lower,{104,175,152,1},0x0c0c24);
        fill(lower,{124,38,name_width,10},name_ink);
        for(int i=0;i<count;++i){
            const int y=64+36*i;
            if(i==row)fill(lower,{122,y,130,33},0x2cefb6);
            fill(lower,{125,y+2,40,10},letter);
            if(i)fill(lower,{163,y+15,64,8},0x142434);
            else fill(lower,{124,y+19,58,11},master);
            fill(lower,{189,y+20,62,12},plate);
        }
    };
    viewer_fitting_room::Tracker t;viewer_law::Assets assets;viewer_shop::IconMemory icons;View view;
    assets.font.chars.push_back(' ');assets.font.image.assign(12,0);
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
    auto known=[&](bool on){t.active=t.unit.ok=on;t.unit_menu=t.unit.roster=true;t.unit.record=0x02120000;t.name[0]=t.job_name[0]='A';};
    auto go=[&]{view.update(upper.data(),lower.data(),wide.data(),384,t,assets,icons,ram.data());};
    auto count=[&](uint32_t p){return std::count(view.canvas.begin(),view.canvas.end(),p);};
    auto extent=[&](uint32_t p){
        int left=width,right=-1,top=viewer_clan::height,bottom=-1;
        for(int y=0;y<viewer_clan::height;++y)for(int x=0;x<width;++x)if(view.canvas[size_t(y*width+x)]==p){
            left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}
        return Rect{left,top,right-left+1,bottom-top+1};
    };
    CHECK(!page::places(nullptr));
    for(const uint8_t tongue:{0,2,3}){
        speak(tongue);
        // The kept unit is the inventory's own; the window's tracker has let go of it on this page.
        view.reset();known(true);open(Up::inventory,0,0);unit_above();panel(0,0);go();CHECK(view.unit.unit.ok);
        known(false);
        open(Up::item,3,1);
        const auto at=page::places(ram.data());
        CHECK(at && at->heading.w==(tongue==0?26:tongue==2?43:36) && at->list.w==(tongue==0?51:tongue==2?72:81));
        const auto list=page::read_list({ram.data()});CHECK(list.ok && list.focused && list.count==3 && list.row==1);
        CHECK(gear::read({ram.data()}).slot==1);
        // On its way: one column to go. The inventory stays in view with its own number, and takes no touch.
        view.visible=true;view.native_pair=false;view.drawn=View::inventory_card;view.canvas.assign(384*216,0x445566);
        panel(3,1);lower[150*256+103]=0xa29a6d;go();
        CHECK(view.visible && !view.native_pair && view.layout_id()==View::inventory_card && view.canvas[0]==0x445566 && view.hits.pieces.empty());
        // Landed. Every piece is there whole: MASTER, three jobs, both changes and the yellow mark.
        panel(3,1);go();
        CHECK(view.visible && view.layout_id()==View::item_card && !view.hits.pieces.empty());
        CHECK(count(name_ink) == name_width * 10);
        CHECK(count(master)==58*11);CHECK(count(plate)==3*62*12);CHECK(count(minus)==22*10 && count(plus)==15*10);CHECK(count(mark_yellow)>=100);
        CHECK(extent(master).x+58<=extent(plate).x);
        // The changes stand left of the monument (its ink begins two columns into its block), never on it.
        const auto to=page::unit_places({&assets},viewer_jobs_cards::stat_words({&assets}));
        CHECK(to.stats.x==3 && to.stats.y==25 && to.keep==page::change_room);
        CHECK(extent(minus).y==80 && extent(plus).y==93); // Attack and Defense stay with rows five and six.
        CHECK(page::info_pill(lower.data(),true).y>=to.vitals.y+to.vitals.h+2);
        const int monument=to.stats.x+to.stats.w-viewer_monument::from_right;
        CHECK(extent(minus).x+22<=monument+2 && extent(minus).x>monument-page::change_room-3);
        CHECK(to.gear.w>=page::shared::gear_least && to.gear.x+to.gear.w<to.skills.x && to.skills.x+to.skills.w==page::shared::panel_right);
        // L: the jobs, whole to their last row, with the item beside them. The pictures between the two keep the old card.
        upper.assign(256*192,0x001020);go();CHECK(view.visible && view.layout_id()==View::item_card && view.hits.pieces.empty());
        jobs_above();go();CHECK(view.visible && view.layout_id()==View::item_jobs_card && !view.hits.pieces.empty());
        CHECK(count(name_ink) == name_width * 10);
        CHECK(count(master)==58*11);CHECK(count(plate)==3*62*12);CHECK(!count(minus));
        for(int x:{0,100,255})CHECK(view.canvas[size_t((page::grid.y+1+187)*width+page::grid.x+2+x)]==upper[size_t(187*256+x)]);
        bool edge=false;for(int y=page::grid.y+page::grid.h-4;y<page::grid.y+page::grid.h;++y)edge|=view.canvas[size_t(y*width+page::grid.x+130)]==0x34beff;
        CHECK(edge);
        // The Help box's first and last picture have no Help in memory, but it lies on the item's name and the heading:
        // those stay as they were, and only the buttons take a touch (Dec 22, pictures 4073 and 4136).
        unit_above();go();CHECK(view.layout_id()==View::item_card && !view.hits.pieces.empty());
        const auto open_page=view.canvas;const auto touches=view.hits.pieces.size();
        fill(lower,{2,4,252,52},0x207a80);go();
        CHECK(view.visible && view.layout_id()==View::item_card && view.hits.pieces.size()<touches && view.canvas==open_page);
        // It grows out of the middle of the heading and shrinks back into it: small, it leaves the right side free.
        for(const Rect box:{Rect{120,30,16,3},Rect{97,26,61,12},Rect{81,22,93,19}}){
            panel(3,1);fill(lower,box,0x247d86);go();
            CHECK(view.visible && view.layout_id()==View::item_card && view.hits.pieces.size()<touches && view.canvas==open_page);
        }
        panel(3,1);go();CHECK(view.hits.pieces.size()==touches);
        {   // The heading of the abilities is ten rows high, with its shadow: all of them stay under Help (Dec 22, 4073).
            const auto heading=[&]{panel(3,1);fill(lower,{120,53,40,10},0x004575);};
            heading();go();const auto whole=view.canvas;
            const auto rows=[&](const std::vector<uint32_t>& c){int rows_found=0;for(int y=0;y<216;++y){bool any=false;for(int x=130;x<240;++x)any|=c[size_t(y*384+x)]==0x004575;rows_found+=any;}return rows_found;};
            CHECK(rows(whole)==10);
            heading();fill(lower,{2,4,252,52},0x207a80);go();CHECK(view.canvas==whole);
            panel(3,1);go();
        }
        // Back to the inventory: its upper screen still slides in, and what would be copied from it is torn (4247). The
        // item's page stays until the rim stands in its place.
        known(true);open(Up::inventory,0,0);word(viewer_fitting_room::unit_ptr_addr,0x02120000);view.unit_record=0x02120000;
        const int first_row = tongue == 0 ? 39 : 38;
        fill(lower, {0, 0, 256, 192}, 0x3865ba);
        fill(lower, {0, 27, 256, tongue == 0 ? 9 : 8}, 0x0c1c86);
        fill(lower, {33, first_row, 16, 16}, 0x86ae96);
        fill(lower, {230, 175, 22, 1}, 0x652c0c);
        for(int i=0;i<20;++i){go();CHECK(view.visible && !view.native_pair && view.layout_id()==View::item_card && view.hits.pieces.empty());}
        CHECK(count(name_ink) == name_width * 10);
        fill(upper,{131,0,1,192},0x000830);fill(upper,{132,0,1,192},0x69bafb);fill(upper,{133,0,5,94},0x3071db);
        go();
        CHECK(view.visible && !view.native_pair && view.layout_id() == View::inventory_card);
        CHECK(!count(name_ink) && count(0x86ae96) == 16 * 16);
        const auto on_list = viewer_clan::touch(view.hits, width, 216, 154, 37);
        CHECK(on_list.x == 35 && on_list.y == 192 + first_row);
        CHECK(viewer_clan::touch(view.hits, width, 216, 3, 199).y == 192 + 177);
        CHECK(viewer_clan::touch(view.hits, width, 216, 341, 198).y == 192 + 175);
    }
    // The longest names fit beside MASTER and the job in the wide box: 99 columns in French; 96 in Spanish, where the box is
    // narrowest and MASTER is a star that begins 20 columns into its place.
    CHECK(5+page::name_x+page::longest<=251-67-63 && 5+page::name_x+96<=page::least_w-67-63+20);
    // The unit is kept from the inventory also while the tracker is still looking for one of its numbers. The page shows
    // them all; where one cannot be read either, both DS screens.
    speak(0);view.reset();known(true);t.active=false;open(Up::inventory,0,0);unit_above();panel(0,0);go();CHECK(view.unit.unit.ok && !view.unit.active);
    known(false);open(Up::item,3,1);panel(3,1);go();CHECK(!view.visible && view.native_pair);
    view.unit.active=true;go();CHECK(view.visible && view.layout_id()==View::item_card);
    // An item that teaches nothing: no ability, no mark, the page all the same.
    speak(0);open(Up::item,0,0);unit_above();panel(0,0);go();CHECK(view.visible && view.layout_id()==View::item_card && !count(master));
    // Never readable: the card in view for the longest way in, then both DS screens and not the lower one alone; the page
    // itself as soon as it can be read. A language without places: both at once.
    open(Up::item,2,0);panel(2,0);lower[150*256+103]=0;
    for(int i=0;i<View::max_item_wait;++i){go();CHECK(view.visible && !view.native_pair && view.hits.pieces.empty());}
    for(int i=0;i<3;++i){go();CHECK(!view.visible && view.native_pair && !view.layout_id());}
    panel(2,0);go();CHECK(view.visible && !view.native_pair && view.layout_id()==View::item_card);
    speak(7);go();CHECK(!view.visible && view.native_pair);
    speak(0);go();CHECK(view.visible && !view.native_pair);
    CHECK(viewer_card_number::different(viewer_card_number::all) && !viewer_card_number::text_page(View::slots_card) &&
          viewer_card_number::text_page(View::item_card) && viewer_card_number::text_page(View::item_jobs_card));
    constexpr uint64_t twice[]={3,18,19,18};CHECK(!viewer_card_number::different(twice));
}
// "was <item>" stands in the strip's header row and on no ability: a name's letters begin 12 rows under the strip's edge,
// the label's own are rows 4 to 12 of its cell (Buster Sword, Dec 22: it lay on two rows of the third name).
// The words under the inventory's list, with the rows of letters counted in recorded pictures: up to four lines (134 of 411
// items in English, 90 in French, 87 in Spanish), which sent the whole page to both DS screens until Dec 22.
static void test_item_words(){
    namespace gear=viewer_party_equipment;
    constexpr uint32_t letter=0xcfe7df,outline=0x1c243c,glass=0x345969,sign=0xefd700;
    struct Sample {int first;std::vector<int> rows;};
    const std::vector<Sample> samples[]={
        {{117,{2,15,13,34,29,31,26,26,32,2,4}},{134,{14,9,96,66,80,61,61,86,2,4}},{148,{20,16,96,63,68,60,62,76,5,8}},{161,{7,6,84,61,67,57,56,70,2,2}}},
        {{117,{1,1,4,13,12,29,23,27,18,18,31,1,1}},{135,{2,11,7,94,71,92,62,62,94,3,5}},{149,{3,11,7,87,69,88,60,61,93,5,8}},{162,{3,11,7,87,69,88,60,61,93,5,8}}},
        {{119,{6,7,4,33,25,31,27,27,42,1,1}},{134,{1,13,7,86,65,83,60,58,91,4,4}},{148,{1,7,5,67,48,57,46,48,63,1,1}}},
        {{118,{3,3,7,7,6,5,5,6}},{134,{18,15,102,74,90,71,71,96,2,4}}}};
    for(const auto& sample:samples){
        std::vector<uint32_t> lower(256*192,glass);
        int letters=0;std::vector<int> bases;
        for(const auto& l:sample){
            int base=0,drop=0;
            for(size_t k=0;k<l.rows.size();++k){
                for(int i=0;i<l.rows[k];++i)lower[(size_t(l.first)+k)*256+10+size_t(i)]=letter;
                letters+=l.rows[k];
                const int next=k+1<l.rows.size()?l.rows[k+1]:0;
                if(l.rows[k]-next>drop){drop=l.rows[k]-next;base=l.first+int(k);}
            }
            bases.push_back(base);
        }
        lower[size_t(sample[0].first+5)*256+140]=letter;++letters; // the word behind an element's sign
        for(int y=-10;y<3;++y)for(int x=120;x<133;++x)lower[size_t((bases[0]+y)*256+x)]=sign;
        const gear::ItemWords words(lower.data());
        CHECK(words.count==int(sample.size()));
        for(int i=0;i<words.count;++i)CHECK(words.line[size_t(i)].base==bases[size_t(i)]);
        viewer_shop_cards::Canvas c(384*216,0);
        CHECK(gear::item_words(c,lower.data(),103,gear::details_end));
        CHECK(std::count(c.begin(),c.end(),letter)==letters && std::count(c.begin(),c.end(),sign)==13*13);
        CHECK((std::find(c.begin(),c.end(),sign)-c.begin())%width==249);
        // A line about the item may be 239 columns of letters (240 with its space; the longest of all items in English,
        // French and Spanish): whole, and inside the box.
        for(int x:{10,248}){lower[size_t(bases.back()-3)*256+size_t(x)]=letter;lower[size_t(bases.back()-3)*256+size_t(x==10?9:249)]=outline;}
        viewer_shop_cards::Canvas full(384*216,0);
        CHECK(gear::item_words(full,lower.data(),103,gear::details_end));
        int left=384,right=0;
        for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(full[size_t(y*384+x)]==letter || full[size_t(y*384+x)]==outline){left=std::min(left,x);right=std::max(right,x);}
        CHECK(left==138 && right==378 && right-left==240);
        int first=0,last=0;
        for(int y=0;y<216;++y){
            const auto n=[&](int row){return std::count(c.begin()+row*384,c.begin()+(row+1)*384,letter);};
            if(!n(y))continue;
            if(!first)first=y;
            last=y;
        }
        CHECK(first>=105 && last<=gear::details_end-4); // inside the box's rims, with room for the outline below
    }
    {   // "pain." and "un reino.": no tall letter in the line, so the dot of the i stands alone with an empty row under it. One line.
        std::vector<uint32_t> low(256*192,glass);
        const auto put=[&](int y,int n){for(int i=0;i<n;++i)low[size_t(y*256+10+i)]=letter;};
        for(int first:{118,135})for(int k=0;k<9;++k)put(first+k,k==7?60:30);
        put(149,2);for(int k=0;k<6;++k)put(151+k,k==5?20:10);
        const gear::ItemWords words(low.data());
        CHECK(words.known && words.count==3 && words.line[2].first==149 && words.line[2].base==156 && words.line[2].last==156);
        for(int k=0;k<8;++k)put(161+k,k==7?60:30); // a fourth line after it is still one more line
        const gear::ItemWords more(low.data());CHECK(more.known && more.count==4);
    }
    // Five lines, or a letter at the screen's edge: not drawn, both DS screens.
    std::vector<uint32_t> lower(256*192,glass);viewer_shop_cards::Canvas c(384*216,0);
    CHECK(gear::item_words(c,lower.data(),103,gear::details_end));
    for(int i=0;i<5;++i)for(int y=0;y<8;++y)lower[size_t((115+11*i+y)*256+20)]=letter;
    CHECK(!gear::item_words(c,lower.data(),103,gear::details_end));
    std::fill(lower.begin(),lower.end(),glass);lower[120*256+250]=outline;lower[120*256+100]=letter;
    CHECK(!gear::item_words(c,lower.data(),103,gear::details_end));
}
static void test_was_label(){
    namespace gear=viewer_party_equipment;
    constexpr uint32_t letter=0xcfe7df,label=0x87b9bf,ground=0x08b2b2;
    viewer_law::Assets assets;
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
    auto& font=assets.font;font.chars={'x'};font.width={8};
    font.image={1,0,6,0,0,0,4+4*9,4<<4,0,0};for(int i=0;i<9;++i)for(int k:{0xff,0xff,0,0})font.image.push_back(uint8_t(k));
    std::vector<uint32_t> upper(256*192,ground);
    for(int i=0;i<3;++i)for(int y=2;y<31;++y)for(int x=139;x<251;++x)upper[size_t((88+32*i+y)*256+x)]=letter;
    gear::State s;s.page=gear::Page::inventory;s.slot=0;
    viewer_fitting_room::Tracker t;t.shown.id=1;t.equipment[0].ok=true;t.equipment[0].id=2;t.equipment[0].name[0]='x';
    for(int count:{2,3}){
        viewer_shop_cards::Canvas c(384*216,0);
        gear::item_details(c,{&assets},t,upper.data(),false,count,s);
        CHECK(std::count(c.begin(),c.end(),letter)==count*29*112);
        CHECK(std::count(c.begin(),c.end(),label)==8*9);
        int top=0;while(std::find(c.begin()+top*384,c.begin()+(top+1)*384,label)==c.begin()+(top+1)*384)++top;
        int edge=0;while(c[size_t(edge*384+100)]!=0x62cfcc)++edge;
        CHECK(top>edge);
    }
}
// The Item List's pictures begin one row higher in French and Spanish. They are whole in every language.
static void test_item_list_keeps_whole_pictures() {
    constexpr uint32_t list_ground = 0x3865ba, picture = 0x86ae96;
    constexpr int row_y = 39, picture_x = 30, picture_size = 16;
    for (const int first_picture_y : {row_y, row_y - 1}) {
        Canvas lower(ds_pixels, list_ground);
        for (int y = first_picture_y; y < first_picture_y + picture_size; ++y) {
            std::fill_n(lower.begin() + y * 256 + picture_x, picture_size, picture);
        }
        Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
        viewer_shop_cards::Layout touch_places;
        Painter painter{card, touch_places, nullptr};
        painter.draw_icon(lower.data(), picture_x, row_y, 19, 73);
        CHECK(std::count(card.begin(), card.end(), picture) == picture_size * picture_size);
        CHECK(std::count(card.begin(), card.end(), list_ground) == 0);
    }
}
// An item's picture is as high as a row of our list. Its last ds_pixels, the foot of a staff, must not be left out.
static void check_inventory_pictures(int first_picture_y, int last_heading_y) {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t list_ground = 0x3865ba;
    constexpr uint32_t picture = 0x86ae96;
    constexpr int picture_x = 33, picture_size = 16, row_step = 18, visible_rows = 4;
    Canvas lower(ds_pixels, list_ground);
    for (int y = 27; y <= last_heading_y; ++y) {
        std::fill_n(lower.begin() + y * 256, 256, 0x0c1c86);
    }
    for (int row = 0; row < visible_rows; ++row) {
        for (int y = 0; y < picture_size; ++y) {
            const int left = (first_picture_y + row * row_step + y) * 256 + picture_x;
            std::fill_n(lower.begin() + left, picture_size, picture);
        }
    }
    lower[static_cast<size_t>(first_picture_y * 256 + 21)] = 0x003051; // the mark beside the item
    std::fill_n(lower.begin() + 175 * 256 + 230, 22, 0x652c0c); // Back
    gear::State list;
    list.page = gear::Page::inventory;
    list.first = 0;
    list.row = 0;
    list.length = visible_rows;
    Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
    viewer_shop_cards::Layout touch_places;
    CHECK(gear::inventory(card, touch_places, list, lower.data()));
    const auto drawn = std::count(card.begin(), card.end(), picture);
    CHECK(drawn == visible_rows * picture_size * picture_size);
    CHECK(card[37 * width + 142] == 0x003051);
    // Leave the unit on the left intact. Every row on the right still points at the same lower-screen item.
    for (int y = 0; y < gear::details_end; ++y) {
        const auto line = card.begin() + y * width;
        CHECK(std::count(line, line + 135, 0u) == 135);
    }
    for (int row = 0; row < visible_rows; ++row) {
        const int y = 37 + row * 16;
        CHECK(card[static_cast<size_t>(y * width + 154)] == picture);
        const auto tapped = viewer_clan::touch(touch_places, width, viewer_clan::height, 154, y);
        CHECK(tapped.x == 35 && tapped.y == 192 + first_picture_y + row * row_step);
        CHECK(viewer_clan::touch(touch_places, width, viewer_clan::height, 22, y).x == -1);
    }
    CHECK(viewer_clan::touch(touch_places, width, viewer_clan::height, 3, 199).y == 192 + 177);
    CHECK(viewer_clan::touch(touch_places, width, viewer_clan::height, 341, 198).y == 192 + 175);
}
// The longest names, 94 columns wide, end with their outline on column 141. Nothing of it goes into the gap before the
// numbers.
static void test_inventory_gap_beside_long_name() {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t list_ground = 0x3865ba, outline = 0x1c243c, unusable_outline = 0x0c101c;
    constexpr int first_row_y = 39, row_step = 18, letter_rows = 12, name_x = 47;
    const auto draw = [&](int name_columns) {
        Canvas lower(ds_pixels, list_ground);
        for (const auto& [row, colour] : {std::pair{0, outline}, std::pair{1, unusable_outline}}) {
            for (int y = 0; y < letter_rows; ++y) {
                std::fill_n(lower.begin() + (first_row_y + row * row_step + 2 + y) * 256 + name_x, name_columns, colour);
            }
        }
        gear::State list;
        list.page = gear::Page::inventory;
        list.first = 0;
        list.row = 0;
        list.length = 2;
        Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
        viewer_shop_cards::Layout touch_places;
        CHECK(gear::inventory(card, touch_places, list, lower.data()));
        return std::pair{std::count(card.begin(), card.end(), outline),
                         std::count(card.begin(), card.end(), unusable_outline)};
    };
    for (const int name_columns : {60, 94, 95}) {
        const auto [usable, unusable] = draw(name_columns);
        CHECK(usable == name_columns * letter_rows);
        CHECK(unusable == name_columns * letter_rows);
    }
}
static void test_inventory_keeps_whole_pictures() {
    check_inventory_pictures(39, 35); // English
    check_inventory_pictures(38, 32); // French
    check_inventory_pictures(38, 34); // Spanish
}
// A list longer than its box: both arrows of the bar beside it keep all their rows and columns, and stay off the edge.
static void draw_scroll_bar(Canvas& lower, int left, int top) {
    constexpr int bar_rows = 72;
    constexpr int half_widths[viewer_scroll_bar::arrow_rows] = {1, 2, 3, 4, 5, 6, 6};
    for (int row = 0; row < viewer_scroll_bar::arrow_rows; ++row) {
        const int half = half_widths[row];
        for (const int y : {top + row, top + bar_rows - 1 - row}) {
            std::fill_n(lower.begin() + y * 256 + left + 6 - half, 2 * half, viewer_scroll_bar::arrow_colour);
        }
    }
    for (int y = top + 9; y < top + bar_rows - 9; ++y) {
        std::fill_n(lower.begin() + y * 256 + left + 2, 8, 0x143c55);
    }
}
static void check_inventory_scroll_bar(int first_picture_y, int last_heading_y, int left) {
    namespace gear = viewer_party_equipment;
    constexpr int whole_arrow = 2 * (1 + 2 + 3 + 4 + 5 + 6 + 6), edge_y = 101;
    Canvas lower(ds_pixels, 0x3865ba);
    for (int y = 27; y <= last_heading_y; ++y) {
        std::fill_n(lower.begin() + y * 256, 256, 0x0c1c86);
    }
    for (int x = 0; x < 256; ++x) {
        lower[static_cast<size_t>(23 * 256 + x)] = x % 2 ? 0x75beef : 0x79c3f3; // the upper edge, over a room behind it
    }
    draw_scroll_bar(lower, left, first_picture_y - 1);
    gear::State list;
    list.page = gear::Page::inventory;
    list.first = 0;
    list.row = 0;
    list.length = 9;
    Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
    viewer_shop_cards::Layout touch_places;
    CHECK(gear::inventory(card, touch_places, list, lower.data()));
    CHECK(std::count(card.begin(), card.end(), viewer_scroll_bar::arrow_colour) == 2 * whole_arrow);
    const auto edge = card.begin() + (edge_y - 1) * viewer_clan::width; // the row before it stays free
    CHECK(std::count(edge, card.end(), viewer_scroll_bar::arrow_colour) == 0);
    const auto up = viewer_clan::touch(touch_places, width, viewer_clan::height, 371, 38);
    const auto down = viewer_clan::touch(touch_places, width, viewer_clan::height, 371, 99);
    CHECK(up.x == left + 5 && up.y == 192 + first_picture_y - 1);
    CHECK(down.x == up.x && down.y == up.y + 71);
    for (int x = 140; x < 372; ++x) {
        CHECK(card[static_cast<size_t>(edge_y * viewer_clan::width + x)] == 0x759cea); // no row of the list over it
        CHECK(card[static_cast<size_t>(24 * viewer_clan::width + x)] == 0x15384e);
        CHECK(card[static_cast<size_t>(25 * viewer_clan::width + x)] == 0x759cea);
    }
}
static void test_inventory_keeps_whole_arrows() {
    check_inventory_scroll_bar(39, 35, 229); // English
    check_inventory_scroll_bar(38, 32, 229); // French
    check_inventory_scroll_bar(38, 34, 228); // Spanish
}
// "Broadsword (2-H) / * Earth": the element's sign between the words is on our page too, and so is the one in the line about
// an effect. A dim figure behind the glass is no sign.
static void test_item_list_keeps_element_signs() {
    constexpr uint32_t glass = 0x395c6c, letters = 0xcfe7df, sign_colour = 0xffae24, figure = 0x5c4c6c;
    Canvas lower(ds_pixels, glass);
    const auto fill = [&](int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = y; row < y + rows; ++row) {
            std::fill_n(lower.begin() + row * 256 + x, columns, colour);
        }
    };
    for (const int line_y : {116, 133}) {
        fill(8, line_y, 60, 9, letters);
        fill(72, line_y - 1, 9, 12, sign_colour);
        fill(86, line_y, 30, 9, letters);
        fill(130, line_y - 1, 8, 12, figure);
    }
    Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
    viewer_shop_cards::Layout touch_places;
    viewer_law::Assets assets;
    Painter painter{card, touch_places, &assets};
    viewer_shop::Item item;
    item.ok = true;
    item.effect = 1;
    painter.draw_description(lower.data(), item);
    CHECK(std::count(card.begin(), card.end(), sign_colour) == 2 * 9 * 12);
    CHECK(std::count(card.begin(), card.end(), figure) == 0);
}
// The bar of the Item List stands one column further left in Spanish. Its arrows keep all their columns there too.
static void test_item_list_keeps_whole_arrows() {
    constexpr int whole_arrow = 2 * (1 + 2 + 3 + 4 + 5 + 6 + 6), top = 37;
    for (const int left : {229, 228}) {
        Canvas lower(ds_pixels, 0x3865ba);
        draw_scroll_bar(lower, left, top);
        Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), 0);
        viewer_shop_cards::Layout touch_places;
        Painter painter{card, touch_places, nullptr};
        painter.draw_rows(lower.data());
        CHECK(std::count(card.begin(), card.end(), viewer_scroll_bar::arrow_colour) == 2 * whole_arrow);
    }
}
// The Item List itself, with a party that owns something of all eight kinds: the first icon, chosen, is whole.
static void test_item_list_with_eight_kinds(const Canvas& upper, Canvas list_page, const viewer_shop::Tracker& shop,
                                            const Canvas& page_without_bar) {
    const kind_bar_picture::Bar bar;
    const kind_bar_picture::Picture picture(bar);
    const Canvas original = list_page;
    std::copy_n(picture.pixels.begin(), 22 * 256, list_page.begin());
    for (const int x : {8, 247, 251}) {
        const size_t arrow_pixel = static_cast<size_t>(12 * 256 + x); // the page is recognised by these
        list_page[arrow_pixel] = original[arrow_pixel];
    }

    State state;
    state.update(upper.data(), list_page.data(), shop, nullptr);
    CHECK(state.visible && state.has_whole_list);

    const auto card_at = [](const Canvas& card, int ds_x, int ds_y) {
        return card[static_cast<size_t>((19 + ds_y) * width + ds_x + 105)];
    };
    for (int x = bar.first_icon; x < bar.first_icon + 8; ++x) {
        CHECK(card_at(state.canvas, x, 1) == kind_bar_picture::chosen_outline);
    }
    for (int y = 14; y <= 20; ++y) {
        CHECK(card_at(state.canvas, bar.first_icon + 8, y) == kind_bar_picture::shadow);
    }
    for (const int x : {113, 130, 150, 240}) {
        for (const int y : {1, 2, 3, 20}) {
            CHECK(card_at(state.canvas, x, y) == card_at(page_without_bar, x, y));
        }
    }
}
static void test_equipment_category_edges(){
    Canvas lower(256*192,0x9a9367), wide(width*viewer_clan::height,0);
    viewer_clan::Layout hits;
    lower[256+162]=0xf7a614; // Crown above the old bar.
    lower[2*256+161]=0x5d2400; // Its original dark outline.
    lower[20*256+165]=0; // A black sprite pixel protrudes through the old bottom rule.
    for(bool expanded:{false,true}){
        const int x=expanded?64:122,y=expanded?4:2;
        hits.pieces.clear();
        viewer_party_equipment::inventory_header(wide,hits,lower.data(),expanded);
        CHECK(wide[(y+1)*width+x+162]==0xf7a614 && wide[(y+2)*width+x+161]==0x5d2400);
        CHECK(wide[(y+1)*width+x+159]!=0x9a9367 && wide[(y+20)*width+x+165]==0);
        const auto touch=viewer_clan::touch(hits,width,viewer_clan::height,x+162,y+1);
        CHECK(touch.x==162 && touch.y==193);
    }
}
// Sort hides the first three rows. Two lists with different first icons can have identical lower screens.
static Canvas sort_screen(Canvas lower) {
    // The tab, panel and description probes of viewer_shop::item_list_dimmed.
    lower[12 * ds_width + 251] = 0x694d18;
    lower[110 * ds_width + 64] = 0x0c183c;
    lower[150 * ds_width + 196] = 0x142830;
    lower[150 * ds_width + 250] = 0x142830;
    CHECK(viewer_shop::item_list_dimmed(lower.data()));
    constexpr int fourth = ds_row_y(3) + 5;
    lower[fourth * ds_width + 31] = 0x753c00;
    lower[fourth * ds_width + 50] = 0x5d6965;
    lower[fourth * ds_width + 170] = 0x5d7171;
    CHECK(lower[(ds_row_y(0) + 5) * ds_width + 31] == message_ground);
    return lower;
}

static void check_sort_rejections(const State& known, const Canvas& saved, std::vector<uint8_t>& ram,
                                  uint32_t question) {
    const auto rejects = [&](Canvas words, const uint8_t* memory) {
        State previous = known;
        CHECK(!previous.restore_sort_list(words, memory, nullptr));
        CHECK(words.empty() && previous.list_picture.empty() && !previous.has_whole_list);
    };
    rejects(saved, nullptr); // no known owner
    auto truncated = saved;
    truncated.pop_back();
    rejects(truncated, ram.data());
    State incomplete = known;
    clear_description(incomplete.list_picture);
    CHECK(incomplete.save_sort_list(ram.data()).empty());
    incomplete = known;
    incomplete.has_whole_list = false;
    CHECK(incomplete.save_sort_list(ram.data()).empty());

    const auto write_word = [&](uint32_t address, uint32_t value) {
        std::memcpy(ram.data() + address - viewer_shop::ram_base, &value, sizeof(value));
    };
    write_word(viewer_shop::selected_item_addr, saved.front() + 1);
    CHECK(known.save_sort_list(ram.data()).empty());
    rejects(saved, ram.data());
    write_word(viewer_shop::selected_item_addr, saved.front());
    write_word(question + message_window::phase, 4); // the question is closing
    CHECK(known.save_sort_list(ram.data()).empty());
    rejects(saved, ram.data());
}

static void check_loaded_sort(State known, Screen upper, const Canvas& lower, std::vector<uint8_t> ram,
                              uint32_t question) {
    constexpr uint32_t item = 42;
    std::memcpy(ram.data() + viewer_shop::selected_item_addr - viewer_shop::ram_base, &item, sizeof(item));
    known.pictured_item = item;
    // Description rim in the normalized copy. A cleared description must not pass for the whole list.
    for (int x : {5, 127, 249}) {
        known.list_picture[113 * ds_width + x] = bar_outline;
    }
    for (int y : {ds_row_y(0) + 5, ds_row_y(3) + 5}) {
        known.list_picture[y * ds_width + 31] = 0xff8600;
        known.list_picture[y * ds_width + 50] = light_letter;
        known.list_picture[y * ds_width + 170] = 0xcff7f7;
    }
    const viewer_shop::Tracker shop; // a cold tracker has not seen a clear list yet
    const auto draw = [&](State& page) {
        page.update(upper, lower.data(), shop, nullptr, nullptr, false, ram.data());
        CHECK(page.visible && page.page == Page::sort && !page.hits.pieces.empty());
    };
    State alternate = known;
    alternate.list_picture[(ds_row_y(0) + 5) * ds_width + 31] = 0xffffef;
    draw(known);
    draw(alternate);
    // draw_rows places icons at x 19, starting on row 73 with a pitch of 22.
    constexpr int first_icon = (73 + 5) * width + 20;
    constexpr int fourth_icon = first_icon + 3 * 22 * width;
    CHECK(known.canvas[first_icon] != alternate.canvas[first_icon]);
    CHECK(known.canvas[fourth_icon] == alternate.canvas[fourth_icon]);
    const auto saved = known.save_sort_list(ram.data());
    CHECK(saved.size() == 1 + ds_pixels && saved.front() == item);
    for (bool warm : {false, true}) {
        State loaded = warm ? alternate : State{};
        auto words = saved;
        CHECK(loaded.restore_sort_list(words, ram.data(), upper));
        CHECK(words.empty() && !loaded.restore_sort_list(words, ram.data(), upper));
        draw(loaded);
        CHECK(loaded.list_picture == known.list_picture && loaded.pictured_item == known.pictured_item);
        CHECK(loaded.canvas == known.canvas && loaded.save_sort_list(ram.data()) == saved);
        const auto yes = viewer_clan::touch(loaded.hits, width, viewer_clan::height, 93, 128);
        const auto cancel = viewer_clan::touch(loaded.hits, width, viewer_clan::height, 235, 128);
        CHECK(yes.y >= 192 + 52 && yes.y < 192 + 68 && cancel.y >= 192 + 68 && cancel.y < 192 + 84);
    }
    auto invalid = ram;
    check_sort_rejections(known, saved, invalid, question);

    Canvas table(ds_pixels, 0x001841);
    for (int row = 0; row < 14; ++row) {
        for (int y = 6 + row * 12; y < 17 + row * 12; ++y) {
            for (int x = 0; x < ds_width; ++x) {
                table[y * ds_width + x] = x % 64 == 63 ? 0x184159 : 0x185965;
            }
        }
    }
    for (int y = 177; y < 189; ++y) {
        for (int x = 30; x < 226; x += 2) table[y * ds_width + x] = 0xfbdb79;
    }
    CHECK(job_palette(table.data()).light > 0);
    known.list_motion.follow(table.data());
    CHECK(known.save_sort_list(ram.data()).empty());
    known.list_motion = viewer_list_with_jobs::Motion::with_open_table();
    known.update(table.data(), lower.data(), shop, nullptr, nullptr, false, ram.data());
    auto open = known.save_sort_list(ram.data());
    State loaded;
    CHECK(loaded.restore_sort_list(open, ram.data(), table.data()));
    loaded.update(table.data(), lower.data(), shop, nullptr, nullptr, false, ram.data());
    CHECK(loaded.list_motion.is_open() && loaded.canvas == known.canvas);
}

// A state saved under the first hint: what the box covers is there again in the first picture after loading.
static void check_loaded_hint(State page, Screen upper, const Canvas& lower, const viewer_shop::Tracker& shop,
                              const std::vector<uint8_t>& ram) {
    constexpr uint64_t saved_frame = 2301;
    const auto update = [&](State& state, uint64_t frame) {
        state.update(upper, lower.data(), shop, nullptr, nullptr, false, ram.data(), frame);
    };
    update(page, saved_frame);
    page_resume::Words data;
    page_resume::item_list.append(data, saved_frame);
    CHECK(!data.empty());
    for (uint64_t pictures_later : {0u, 1u}) { // in a running game, in a new one
        CHECK(page_resume::item_list.read(data.data(), data.size() * sizeof(uint32_t), saved_frame) == 0);
        State loaded;
        update(loaded, saved_frame + pictures_later);
        CHECK(loaded.page == Page::hint && loaded.canvas == page.canvas);
        CHECK(loaded.hits.pieces.size() == page.hits.pieces.size());
    }
    page_resume::item_list = {};
}

static void test_item_dialogs(const Canvas& background){
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    const uint32_t manager=0x02038000,node=0x02039000;
    const uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    set_open_part_count(word,7);
    for(unsigned i=0;i<7;++i){
        word(0x02130fc8+i*4,0x02030000+i*0x100);word(0x02030000+i*0x100,types[i]);
    }
    word(0x02030000+3*0x100+0x78,7);
    word(0x021299ec,manager);word(manager,node);word(node+0x274,node);
    word(node+0x270,0x166);word(node+0x318,2);word(node+0x320,0x00040003);
    word(node+0x10,0x0010000b);word(node+0x14,0x004800e9);
    State state;
    state.visible=true;state.page=Page::list;state.canvas=background;
    state.list_picture.assign(ds_pixels,0x3865ba);state.has_whole_list=true;
    state.hits.map({1,1,8,8},1,1);
    Canvas upper(ds_pixels,0x102030),lower(ds_pixels,0);
    viewer_shop::Tracker shop;
    auto draw=[&]{state.update(upper.data(),lower.data(),shop,nullptr,nullptr,false,ram.data());};
    CHECK(read_item_dialog(ram.data()).page==Page::sort && !read_item_dialog(ram.data()).is_settled);
    draw();CHECK(state.canvas==background && state.hits.pieces.empty());
    for(int y=18;y<86;++y)std::fill_n(lower.data()+y*256+13,229,0x247d86);
    std::fill_n(lower.data()+25*256+30,20,0xcfe7df);
    word(node+0x288,7);word(node+0x270,0x176);word(node+0x31c,1);
    CHECK(!read_item_dialog(ram.data()).is_settled); // Other or absent global modal.
    word(0x021299f0,node);word(node+0x31c,2);CHECK(!read_item_dialog(ram.data()).is_settled);
    word(node+0x31c,1);CHECK(read_item_dialog(ram.data()).is_settled);
    draw();CHECK(state.page==Page::sort && !state.hits.pieces.empty());
    check_loaded_sort(state, upper.data(), sort_screen(lower), ram, node);
    // After returning from Equipment, the same prompt allocates slots 12/13.
    word(node+0x318,0x10102);word(node+0x320,0x000d000c);word(node+0x31c,0x10001);
    lower[74*256+20]=0xffcf55;lower[74*256+33]=0xff4d0c;
    lower[58*256+20]=0x002445;lower[58*256+33]=0x1c243c;
    draw();CHECK(read_item_dialog(ram.data()).cursor==1 && state.page==Page::sort);
    const auto cancel_selected=state.canvas;
    const auto yes=viewer_clan::touch(state.hits,width,viewer_clan::height,93,128);
    const auto cancel=viewer_clan::touch(state.hits,width,viewer_clan::height,235,128);
    CHECK(yes.y>=192+52 && yes.y<192+68 && cancel.y>=192+68 && cancel.y<192+84);
    CHECK(viewer_clan::touch(state.hits,width,viewer_clan::height,30,60).y<192);
    word(node+0x31c,0x10000);draw();
    CHECK(read_item_dialog(ram.data()).cursor==0 && state.canvas!=cancel_selected);
    const auto confirmed=state.canvas;
    word(node+0x288,4);word(node+0x270,0x170);
    draw();CHECK(state.canvas==confirmed && state.hits.pieces.empty());
    word(manager,0);CHECK(read_item_dialog(ram.data()).is_known && read_item_dialog(ram.data()).page==Page::none);
    word(manager,node);word(node+4,node);CHECK(!read_item_dialog(ram.data()).is_known);
    word(node+4,0x023fffff);CHECK(read_item_dialog(ram.data()).page==Page::none);
    word(node+4,0);word(node,node+4);CHECK(read_item_dialog(ram.data()).page==Page::none);
    word(node,0);word(node+0x320,0xffff000c);CHECK(read_item_dialog(ram.data()).page==Page::none);
    word(node+0x320,0x000c000c);CHECK(read_item_dialog(ram.data()).page==Page::none);
    word(node+0x320,0x000d000c);word(node+0x14,0x003800fc);
    CHECK(read_item_dialog(ram.data()).page==Page::none); // Another two-choice box.
    word(node+0x320,0x00110010);word(node+0x270,0x76);
    CHECK(read_item_dialog(ram.data()).page==Page::none); // Jobs confirmation.
    word(0x021299f0,0);word(node+0x318,0);word(node+0x320,0xffffffff);
    word(node+0x270,0x106);word(node+0x350,1);word(node+0x354,0xffff0000);
    word(node+0x10,0x00100031);word(node+0x14,0x0018009e);
    for(auto phase:{0u,1u,2u,3u,4u}){
        word(node+0x288,phase);
        const auto hint=read_item_dialog(ram.data());
        CHECK(hint.page==Page::hint && hint.is_settled==(phase==2));
    }
    word(node+0x288,2);draw();CHECK(state.page==Page::hint && !state.hits.pieces.empty());
    word(0x021299f0,0x0203a000);word(node+0x354,0xffff0009);
    CHECK(read_item_dialog(ram.data()).is_settled); // Previous Unit Menu retained; the Y button acquired slot 9.
    draw();CHECK(state.page==Page::hint && !state.hits.pieces.empty());
    const auto shown_hint=state.canvas;
    word(node+0x354,0xffffffff);word(node+0x288,4);
    CHECK(read_item_dialog(ram.data()).page==Page::hint && !read_item_dialog(ram.data()).is_settled);
    draw();CHECK(state.canvas==shown_hint && state.hits.pieces.empty());
    word(node+0x288,2);CHECK(!read_item_dialog(ram.data()).is_settled); // Button hasn't been allocated.
    word(node+0x354,0xffff0009);word(node+0x14,0x003800fc);word(node+0x288,1);
    CHECK(read_item_dialog(ram.data()).page==Page::none); // Different message entering with the same mode.
    word(node+0x14,0x0018009e);word(node+0x10,0x00040002);
    CHECK(read_item_dialog(ram.data()).page==Page::none);
    word(node+0x10,0x00100031);word(0x021299f0,0);
    word(node+0x270,0x100);word(node+0x288,4);draw();CHECK(state.hits.pieces.empty());
    {   // The question opens and closes at the game's size (spare, route p-sort: 2662-2670, 2763-2769; it
        // appeared and vanished in one picture). Settled: canvas 300 wide, box.h+16 high, as before.
        const auto put=[&](uint32_t phase,uint32_t mode,int size,uint32_t modal){
            word(node+0x288,phase);word(node+0x270,mode);word(node+0x1a8,size);word(0x021299f0,modal);
        };
        word(node+0x318,2);word(node+0x320,0x000d000c);word(node+0x350,0);word(node+0x31c,1);
        word(node+0x10,0x0010000b);word(node+0x14,0x004800e9);
        State s;s.visible=true;s.page=Page::list;s.canvas=background;s.list_picture.assign(ds_pixels,0x3865ba);s.has_whole_list=true;
        Canvas low(ds_pixels,0);
        const auto go=[&]{s.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());};
        const auto wide_row=[&]{int l=-1,r=-1;for(int x=20;x<364;++x)if(s.canvas[108*width+x]==0x91623e){if(l<0)l=x;r=x;}return l<0?0:r-l+1;};
        int before=0;
        for(int size:{768,1536,2304,3072,3840,4096}){
            put(0,0x166,size,0);go();
            CHECK(s.page==Page::sort && s.hits.pieces.empty());
            CHECK(std::abs(wide_row()-300*size/4096)<=1 && wide_row()>before);before=wide_row();
        }
        CHECK(before==300);
        for(int y=18;y<86;++y)std::fill_n(low.data()+y*256+13,229,0x247d86);
        std::fill_n(low.data()+25*256+30,20,0xcfe7df);
        put(7,0x176,4096,node);go();CHECK(!s.hits.pieces.empty());
        const auto settled=s.canvas;
        {   // Pixel for pixel the picture without a size in memory (the old path).
            State o;o.visible=true;o.page=Page::list;o.canvas=background;o.list_picture=s.list_picture;o.has_whole_list=true;
            word(node+0x1a8,0);o.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());
            CHECK(o.canvas==settled);
        }
        for(int size:{3328,2560,1792,1024,256}){
            put(4,0x176,size,node);go();CHECK(s.hits.pieces.empty() && (wide_row()<before || !before));before=wide_row();
        }
        const auto last=s.canvas;put(4,0x170,0,node);go();CHECK(s.canvas==last);
        // The first-visit hint: no clear list yet, so the box opens over the card that is up (2318-2324).
        word(node+0x318,0);word(node+0x320,0xffffffff);word(node+0x350,1);word(node+0x354,0xffff0009);
        word(node+0x10,0x00100031);word(node+0x14,0x0018009e);
        State h;h.visible=true;h.page=Page::list;h.canvas=background;
        std::fill(low.begin(),low.end(),0);before=0;
        for(int size:{768,1536,2304,3072,3840,4096}){
            put(0,0x106,size,0);h.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());
            int l=-1,r=-1;for(int x=20;x<364;++x)if(h.canvas[108*width+x]==0x91623e){if(l<0)l=x;r=x;}
            const int w=l<0?0:r-l+1;CHECK(std::abs(w-172*size/4096)<=(size<1536?6:1) && w>before && h.hits.pieces.empty());before=w;
        }
        CHECK(before==172); // canvas x 106-277: the DS window is one column wider than the old 16:9 picture showed
        word(node+0x1a8,0);
    }
    {   // Another language: French asks in 209x72, Spanish in 182x88 with one line more. The same boxes, the answers under
        // the question, everything on the card. The hint in two lines too. Not without the Item List.
        word(node+0x270,0x176);word(node+0x288,7);word(node+0x318,2);word(node+0x320,0x000d000c);word(node+0x31c,0);word(0x021299f0,node);
        for(const int lines:{2,3}){
            const int w=lines==2?209:182,h=40+16*lines,x0=(256-w)/2;
            word(node+0x10,0x00100000u|static_cast<uint32_t>(x0));word(node+0x14,static_cast<uint32_t>(h)<<16|static_cast<uint32_t>(w));
            CHECK(read_item_dialog(ram.data()).page==Page::sort && read_item_dialog(ram.data()).is_settled);
            word(0x02030000+3*0x100,0x020deb14);CHECK(read_item_dialog(ram.data()).page==Page::none);word(0x02030000+3*0x100,0x02139d68);
            Canvas low(ds_pixels,0);
            for(int y=18;y<14+h;++y)std::fill_n(low.data()+y*256+x0+2,w-5,0x247d86);
            for(int k=0;k<lines;++k)std::fill_n(low.data()+(24+16*k)*256+x0+12,100,0xcfe7df);       // the question
            for(int k=0;k<2;++k)std::fill_n(low.data()+(24+16*(lines+k))*256+x0+30,20,0xcfe7df);    // Yes, No
            State s;s.visible=true;s.page=Page::list;s.canvas=background;s.list_picture.assign(ds_pixels,0x3865ba);s.has_whole_list=true;
            s.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());
            CHECK(s.page==Page::sort);
            int question=0,last=-1,answer=-1;
            for(int y=0;y<216;++y){int n=0;for(int x=42;x<342;++x)n+=s.canvas[static_cast<size_t>(y*width+x)]==0x563323 || s.canvas[static_cast<size_t>(y*width+x)]==0xffcf6d;
                if(n>=90){++question;last=y;}else if(n>=30)answer=y;}
            CHECK(question==lines && answer>last+16);
            const auto yes_answer=viewer_clan::touch(s.hits,width,viewer_clan::height,100,answer),no_answer=viewer_clan::touch(s.hits,width,viewer_clan::height,240,answer);
            CHECK(yes_answer.y>=192+18+16*lines && yes_answer.y<192+18+16*lines+16 && no_answer.y>=yes_answer.y+16-2);
        }
        word(node+0x318,0);word(node+0x320,0xffffffff);word(node+0x350,1);word(node+0x354,0xffff0009);word(node+0x270,0x106);word(node+0x288,2);
        word(0x021299f0,0);word(node+0x10,0x00100020);word(node+0x14,0x002800c0);
        CHECK(read_item_dialog(ram.data()).page==Page::hint && read_item_dialog(ram.data()).is_settled);
        {   // The first visit: a hint of two lines lies over the first row, which the card has from the list's way in.
            Canvas low(ds_pixels,0x0c183c);
            for(const auto& p:std::array<std::array<int,3>,3>{{{250,12,0x694d18},{196,150,0x142830},{250,150,0x142830}}})low[static_cast<size_t>(p[1]*256+p[0])]=static_cast<uint32_t>(p[2]);
            for(int y=17;y<56;++y)std::fill_n(low.begin()+y*256+43,169,0x247d86);
            std::fill_n(low.begin()+25*256+60,40,0xcfe7df);
            for(int x=50;x<110;x+=3)low[static_cast<size_t>(62*256+x)]=0x5d6965;                 // the second row, dimmed
            State s;s.visible=true;s.page=Page::none;s.canvas=background;s.was_item_list=true;
            s.rows_on_way_in.assign(ds_pixels,0);
            for(int x=50;x<110;x+=3)s.rows_on_way_in[static_cast<size_t>(44*256+x)]=0xcfe7df;
            s.rows_on_way_in[static_cast<size_t>(44*256+170)]=0xcff7f7;
            word(node+0x10,0x00100029);word(node+0x14,0x002800ad);
            s.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());
            CHECK(s.page==Page::hint && !s.has_whole_list);
            for(int x=50;x<110;x+=3){CHECK(s.list_picture[static_cast<size_t>(44*256+x)]==0xcfe7df);CHECK(s.list_picture[static_cast<size_t>(62*256+x)]==0xcfe7df);}
            {   // The box covers the last rows of the bar with the categories: they come from the picture before it opened, and
                // the box's own black rim is never copied as part of the icons.
                auto open=low,before=low;
                for(int y=17;y<56;++y)std::fill_n(before.begin()+y*256+43,169,0x0c183c);
                for(auto* c:{&open,&before})for(int y:{3,20})std::fill_n(c->begin()+y*256,256,0x080404);
                for(int y=17;y<56;++y)std::fill_n(open.begin()+y*256+43,169,y==17?0:0x247d86);
                std::fill_n(open.begin()+25*256+60,40,0xcfe7df);
                std::fill_n(before.begin()+18*256+140,6,0);                                      // the foot of an icon
                before[18*256+12]=open[18*256+16]=0x512808;                                      // the foot of an arrow, which moves
                Canvas sliding(ds_pixels,0x0c183c);                                                 // the same bar, still two rows higher
                std::copy(before.begin()+2*256,before.end(),sliding.begin());
                auto fresh=s,kept=s,moved=s;fresh.bar_picture.clear();kept.bar_picture.clear();moved.bar_picture.clear();
                moved.update(upper.data(),sliding.data(),shop,nullptr,nullptr,false,ram.data());
                moved.update(upper.data(),open.data(),shop,nullptr,nullptr,false,ram.data());
                fresh.update(upper.data(),open.data(),shop,nullptr,nullptr,false,ram.data());
                kept.update(upper.data(),before.data(),shop,nullptr,nullptr,false,ram.data());CHECK(!kept.bar_picture.empty());
                kept.update(upper.data(),open.data(),shop,nullptr,nullptr,false,ram.data());
                CHECK(fresh.page==Page::hint && kept.page==Page::hint && moved.canvas==kept.canvas);
                check_loaded_hint(kept, upper.data(), open, shop, ram);
                const auto beside=undimmed(0x0c183c);                                           // beside the box: as on the screen now
                CHECK(kept.list_picture[18*256+16]==undimmed(0x512808) && kept.list_picture[18*256+12]==beside && kept.list_picture[18*256+140]==0);
                for(int x=236;x<318;++x)CHECK(fresh.canvas[36*width+x]!=0 && kept.canvas[36*width+x]!=0);
                for(int x=0;x<82;++x)CHECK((kept.canvas[37*width+236+x]==0)==(x>=9 && x<15) && fresh.canvas[37*width+236+x]!=0);
            }
            // A letter of the description on its way in lies on the place that tells whether the page is dimmed: no change.
            word(node+0x288,1);word(node+0x1a8,2048);
            {   auto before=s,after=s;auto letter=low;letter[static_cast<size_t>(150*256+196)]=0x5d6965;
                before.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());
                after.update(upper.data(),letter.data(),shop,nullptr,nullptr,false,ram.data());
                CHECK(before.canvas==after.canvas && before.canvas!=s.canvas);
            }
            word(node+0x288,2);word(node+0x1a8,0);
            // Its description is read once the game's box stands still, not on its way in.
            low[static_cast<size_t>(120*256+60)]=0x5d6965;
            s.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());CHECK(s.list_picture[static_cast<size_t>(120*256+60)]==0);
            std::fill_n(low.begin()+113*256,256,0x080404);
            s.update(upper.data(),low.data(),shop,nullptr,nullptr,false,ram.data());CHECK(s.list_picture[static_cast<size_t>(120*256+60)]==0xcfe7df);
            word(node+0x10,0x00100020);word(node+0x14,0x002800c0);
        }
        word(node+0x354,0x000d000c);CHECK(read_item_dialog(ram.data()).page==Page::hint && read_item_dialog(ram.data()).is_settled); // Spanish: two texts
        word(node+0x10,0x00100026);CHECK(read_item_dialog(ram.data()).page==Page::none); // not in the middle
    }
    word(node+0x318,0);word(node+0x320,0xffffffff);word(0x021299f0,0);
    word(node+0x270,0x1066);word(node+0x288,2);
    word(node+0x350,3);word(node+0x354,0x00020001);
    CHECK(read_item_dialog(ram.data()).page==Page::none); // Blizzard Help in the Item List itself.
    state.page=Page::abilities;state.info_picture=lower;draw();CHECK(state.page==Page::help);
    word(node+0x270,0x106);CHECK(read_item_dialog(ram.data()).page==Page::none);
    CHECK(read_item_dialog(nullptr).page==Page::none);
}
// Slots page (v0.4.3 B + rework): on the one roster placement the units stand at the lower left (measured on the
// Equipment screen, slots 2500: canvas x 0-209 from y 118, row by row below), with the game's portrait (x < 76 from
// y 116) and HP card (x < 132 from y 164). No panel or control of the slots page covers any of them.
static void test_equipment_slot_places(){
    namespace gear=viewer_party_equipment;
    struct Band {int top,bottom,left,right;};
    constexpr Band formation[]={{118,119,110,118},{120,131,107,134},{132,143,100,164},{144,155,75,186},{156,167,68,203},
                                {168,179,36,204},{180,191,0,209},{192,203,0,208},{204,215,0,177}};
    auto clear=[&](viewer_layout::Rect r){
        const int x0=r.x,x1=r.x+r.w,y0=r.y,y1=r.y+r.h+1;  // with the box shadow
        for(const auto& f:formation)if(y0<=f.bottom && y1>=f.top && x0<=f.right && x1>=f.left)return false;
        return !(x0<76 && y1>=116) && !(x0<132 && y1>=164) && x0>=0 && y0>=0 && x1<384 && y1<216;
    };
    {
        const auto& places = gear::usual_slots;
        const auto& list = places.list;
        const auto& abilities = places.abilities;
        for (const auto& card : {list, abilities, gear::status_panel, gear::slot_meters,
                                 gear::remove_pill, gear::help_pill, gear::close_help_pill}) {
            CHECK(clear(card));
        }
        // The Optimize row (the last) ends inside the list box; three ability rows fit their column.
        CHECK(gear::slot_row_y + 80 + 14 <= list.y + list.h - 2);
        CHECK(abilities.y + 12 + 3 * 31 <= abilities.y + abilities.h - 2);
        // The list, the ABILITIES column and the status panel do not overlap.
        CHECK(gear::status_panel.x + gear::status_panel.w < list.x && list.x + list.w < abilities.x);
        CHECK(gear::equipment_stat_y(7) + 2 + viewer_fitting_room::PageDigits::glyph_h <=
              gear::status_panel.y + gear::status_panel.h - 4);
        CHECK(gear::status_panel.y + gear::status_panel.h + 2 <= 116);
        CHECK(places.ability_x + 117 <= abilities.x + abilities.w - 2);
        CHECK(gear::inventory_meters.x + gear::inventory_meters.w < gear::inventory_x);
        CHECK(gear::slot_meters.y > abilities.y + abilities.h + 1);
        CHECK(gear::slot_meters.y > list.y + list.h + 1);
        CHECK(gear::slot_meters.y + gear::slot_meters.h + 1 < gear::remove_pill.y);
    }
}
// The Equipment page's buttons follow their words. Places measured on the recorded English, Spanish and French
// screens; the "words" here are plain blocks.
static void test_equipment_buttons(){
    namespace gear=viewer_party_equipment;
    using viewer_layout::Rect;
    constexpr uint32_t word=0xcfe7df,white=0xffffef,back=0x3c6d28;
    std::vector<uint32_t> lower(256*192,back);
    auto dot=[&](int x,int y,uint32_t v){lower[y*256+x]=v;};
    auto key=[&](int x,int y){
        for(int j=1;j<12;++j)for(int i=0;i<12;++i)dot(x+i,y+j,i==0 || i==11?0:white);
        for(int i=5;i<11;++i)dot(x+i,y,0);
    };
    auto letters=[&](int first,int last,int y){for(int x=first;x<=last;++x)if(x%7<4)dot(x,y+4,word);dot(first,y+4,word);dot(last,y+4,word);};
    auto same=[](Rect a,Rect b){return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;};
    struct Case {int remove_key,remove_end,help_end,info_end;Rect remove,help,info;};
    const Case cases[]={{157,250,200,76,gear::remove_pill,gear::help_pill,{3,199,94,16}},
                        {167,235,208,105,{296,155,85,16},{310,174,71,16},{3,199,123,16}},
                        {167,211,235,102,{320,155,61,16},{283,174,98,16},{3,199,120,16}}};
    for(const auto& k:cases){
        std::fill(lower.begin(),lower.end(),back);
        key(k.remove_key,161);letters(k.remove_key+14,k.remove_end,161);key(167,177);letters(181,k.help_end,177);
        const auto remove=gear::round_label(lower.data(),gear::remove_label),help=gear::round_label(lower.data(),gear::help_key);
        CHECK(same(remove,{k.remove_key-1,161,k.remove_end+3-k.remove_key,14}));
        CHECK(same(help,{166,177,k.help_end-164,13}));
        CHECK(same(gear::fitted(gear::remove_pill,gear::remove_label,remove,true),k.remove));
        CHECK(same(gear::fitted(gear::help_pill,gear::help_key,help,true),k.help));
        std::fill(lower.begin(),lower.end(),back);
        dot(4,179,white);dot(20,179,white);letters(35,k.info_end,177);
        viewer_shop_cards::Canvas c(384*216,back);viewer_clan::Layout hits;
        gear::item_info_control(c,hits,lower.data());
        const int right=k.info.x+k.info.w-1;
        CHECK(c[207*384+right]!=back && c[207*384+right+1]==back && c[207*384+k.info.x-1]==back);
        int drawn=0,there=0;
        for(const auto v:c)drawn+=v==word;
        for(const auto v:lower)there+=v==word;
        CHECK(drawn==there);
    }
    // English is to the pixel what the fixed places gave; without a button to read those places stay.
    CHECK(same(gear::fitted(gear::remove_pill,gear::remove_label,gear::remove_label,true),gear::remove_pill));
    std::fill(lower.begin(),lower.end(),back);
    CHECK(same(gear::round_label(lower.data(),gear::remove_label),gear::remove_label));
    CHECK(same(gear::shoulder_label(lower.data(),{0,177,78,13}),{0,177,78,13}));
}
static void test_eligible_footer(){
    using viewer_party_equipment::eligibility::footer;
    constexpr int stride=342;
    constexpr uint32_t solid=0x1e3546,light=0x99aa77,dark=0x708855;
    std::vector<uint32_t> wide(stride*192,dark);
    std::vector<uint32_t> card(384*216,solid);
    const auto blank=card;
    footer(card,nullptr,stride);
    footer(card,wide.data(),stride);
    CHECK(card==blank);
    const int widths[]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    for(int y=0;y<192;++y)for(int x=0;x<stride;++x)
        if(x%32<widths[y%16])wide[y*stride+x]=light;
    footer(card,wide.data(),256);
    CHECK(card==blank);
    wide[180*stride+145]=0xff00ff; // character in the original scene
    footer(card,wide.data(),stride);
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        const auto expected=y<199?solid:(x%32<widths[(y-24)%16]?light:dark);
        CHECK(card[y*384+x]==expected);
    }
}
// A long name with a long job stands in two lines of our own letters. Nothing comes from the DS picture, no letter loses a
// pixel, and the stats keep the rows they have under one line.
static void test_equipment_two_line_header() {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t letter = 0xcfe7df, ds_picture = 0xe85820, border = 0x55bfdb;
    constexpr int text_x = 8, name_y = 1, job_y = 12, first_stat_y = 23, border_row = 112;
    constexpr int below_header = 27; // the first row of the stats' capital letters
    viewer_law::Assets assets;
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    assets.font = outlined_letters();
    const viewer_clan::DrawData data{&assets};
    const Canvas upper(ds_pixels, ds_picture);
    const auto draw = [&](const char* name, const char* job) {
        gear::Tracker unit;
        unit.unit.unit_number = 88;
        std::snprintf(unit.name, sizeof unit.name, "%s", name);
        std::snprintf(unit.job_name, sizeof unit.job_name, "%s", job);
        Canvas card(384 * 216, 0);
        gear::status(card, data, unit, upper.data());
        return card;
    };
    using dev_game_language::Language;
    struct Case {
        Language language;
        const char *name, *job;
    };
    // The longest names and jobs of the game, and a Spanish clan member of usual length.
    const Case cases[] = {{Language::english, "Alys the Ensorceled", "Chocobo Knight"},
                          {Language::french, "S\xE9leb la Noctambule", "Ma\xEEtre-chocobo"},
                          {Language::french, "Aquilon de Camoa", "\xC9rudit d'argile"},
                          {Language::spanish, "Guardi\xE1n del tesoro", "Chocojinete marr\xF3n"},
                          {Language::spanish, "Christopher", "Soldado drag\xF3n"}};
    for (const auto& unit : cases) {
        assets.words.language = unit.language;
        const std::string first_stat = unit.language == Language::french ? "Mobilit\xE9" : "Movilidad";
        assets.words.known[viewer_words::move] = true;
        std::strcpy(assets.words.text[viewer_words::move], first_stat.c_str());
        const Canvas one_line = draw("Al", "Ninja"), two_lines = draw(unit.name, unit.job);
        CHECK(std::count(two_lines.begin(), two_lines.end(), ds_picture) == 0);
        check_whole_letters(two_lines, assets.font, std::string("88 ") + unit.name, text_x, name_y, letter);
        check_whole_letters(two_lines, assets.font, unit.job, text_x, job_y, letter);
        check_whole_letters(two_lines, assets.font, data.word(viewer_words::move), text_x, first_stat_y, letter);
        CHECK(std::equal(two_lines.begin() + below_header * 384, two_lines.end(),
                         one_line.begin() + below_header * 384));
        for (const Canvas* card : {&one_line, &two_lines}) {
            for (int x = 7; x < 127; ++x) {
                CHECK((*card)[border_row * 384 + x] == border);
            }
        }
    }
}

// "Poder magico" (55 columns) has 48 beside a number of three digits, and just enough beside one of two digits. All its
// strokes are there either way.
static void test_long_stat_label_stays_whole() {
    namespace gear = viewer_party_equipment;
    using Digits = viewer_fitting_room::PageDigits;
    constexpr uint32_t letter = 0xcfe7df, yellow = 0xffe720;
    constexpr int label_x = 8, magick = 6;
    const std::string label = "Poder m\xE1gico";
    viewer_law::Assets assets;
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    assets.font = outlined_letters();
    assets.words.language = dev_game_language::Language::spanish;
    assets.words.known[viewer_words::magick] = true;
    std::strcpy(assets.words.text[viewer_words::magick], label.c_str());
    const viewer_clan::DrawData data{&assets};
    CHECK(viewer_shop_cards::advance(data, label) == 55);
    const gear::Tracker unit;
    for (const int digits : {0, 1, 2, 3}) {
        Canvas upper(ds_pixels, 0x123456), card(384 * 216, 0);
        const int first = Digits::cell_right - digits * Digits::cell_w + 1;
        for (int x = first; x <= Digits::cell_right; ++x) {
            upper[Digits::row_y[magick] * 256 + x] = yellow;
        }
        gear::status(card, data, unit, upper.data());
        const int room = digits < 3 ? 55 : 48;
        const auto steps = viewer_jobs_cards::accept::name_steps(data, label, room);
        // One row higher than in English: the last word of the Spanish list has a tail.
        check_whole_letters(card, assets.font, label, label_x, gear::equipment_stat_y(magick) - 3, letter, &steps);
        CHECK(std::count(card.begin(), card.end(), yellow) == digits * Digits::cell_w);
    }
}

// The equipment screen has its own yellow contributions and signed changes.
// A blank row must stay blank even when the unit has a nonzero base value.
static void test_equipment_stat_column() {
    namespace gear = viewer_party_equipment;
    using Digits = viewer_fitting_room::PageDigits;
    constexpr uint32_t yellow = 0xffe720, gain = 0x28d3e3, loss = 0xeb8271, ground = 0x123456;
    viewer_law::Assets assets;
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    const viewer_clan::DrawData data{&assets};
    gear::Tracker tracker;
    Canvas upper(ds_pixels, ground), card(384 * 216, ground);
    for (int row = 0; row < 8; ++row) {
        const int start = Digits::row_y[row] * 256;
        if (row != 1) upper[start + 91] = yellow;
        upper[start + 100] = row % 2 ? gain : loss;
    }
    gear::status(card, data, tracker, upper.data());
    for (int row = 0; row < 8; ++row) {
        constexpr int digit_y[] = {26, 36, 47, 57, 68, 79, 90, 101};
        const int start = digit_y[row] * 384;
        CHECK((card[start + 73] == yellow) == (row != 1));
        CHECK(card[start + 76] == (row % 2 ? gain : loss));
    }
    CHECK(std::count(card.begin(), card.end(), yellow) == 7);
    CHECK(card[27 * 384 + 351] == ground);

    // Spanish has a 55-column stat label. The last comparison pixel must not
    // overwrite either the race head or the badge, even with ink at both edges.
    assets.font = block_letters();
    assets.words.language = dev_game_language::Language::spanish;
    assets.words.known[viewer_words::magick] = true;
    std::strcpy(assets.words.text[viewer_words::magick], "WWWWWWWWWWW");
    CHECK(viewer_shop_cards::advance(data, data.word(viewer_words::magick)) == 55);
    tracker.unit.race = 6;
    const auto head = viewer_shop::race_silhouette(tracker.unit.race);
    constexpr uint32_t head_ink = 0x123abc, badge = 0x00a2aa;
    assets.page_art.rgb[head.pal * 16 + 1] = head_ink;
    // Head row 8, columns 0 through 25, across four 8-pixel tiles.
    for (int i = 0; i < 4; ++i) {
        const auto tile = assets.page_art.tiles.begin() + (head.tile + 4 + i) * viewer_shop::page_art_tile_bytes;
        std::fill_n(tile, i == 3 ? 1 : 4, 0x11);
    }
    std::fill_n(upper.begin() + 176 * 256 + 98, 26, badge);
    upper[(Digits::row_y[1] + 5) * 256 + 120] = gain;
    upper[(Digits::row_y[4] + 1) * 256 + 120] = loss;
    gear::status(card, data, tracker, upper.data());
    CHECK(card[41 * 384 + 101] == gain && card[69 * 384 + 101] == loss);
    CHECK(std::count(card.begin(), card.end(), head_ink) == 26);
    CHECK(std::count(card.begin(), card.end(), badge) == 26);
    for (int x = 103; x <= 128; ++x) {
        CHECK(card[41 * 384 + x] == head_ink && card[69 * 384 + x] == badge);
    }
}

// A taught ability's name may reach DS column 253 ("Piege a gaz aphonisant", French): copied whole, inside the box.
static void test_long_taught_ability(){
    namespace gear=viewer_party_equipment;
    std::vector<uint32_t> upper(ds_pixels,0x08b2b2);
    for(int i=0;i<3;++i)for(int y=93;y<105;++y){upper[static_cast<size_t>((y+i*32)*256+154)]=0xcbe3db;
        upper[static_cast<size_t>((y+i*32)*256+252)]=0xcbe3db;upper[static_cast<size_t>((y+i*32)*256+253)]=0x182038;}
    viewer_law::Assets assets;const viewer_clan::DrawData d{&assets};
    const auto ends=[&](bool slot,int count,int x,int y,int rim,const gear::SlotsPlaces& places=gear::usual_slots){
        std::vector<uint32_t> c(viewer_clan::width*viewer_clan::height,0x808080);
        gear::item_details(c,d,gear::Tracker{},upper.data(),slot,count,gear::State{},places);
        const auto at=[&](int px){return c[static_cast<size_t>(y*viewer_clan::width+px)];};
        CHECK(at(x+17)==0xcbe3db && at(x+115)==0xcbe3db && at(x+116)==0x182038);
        for(int px=x+117;px<rim;++px)CHECK(at(px)==0x08b2b2);
        CHECK(x+117<rim && at(rim)==0x62cfcc);
    };
    {
        const auto& places = gear::usual_slots;
        const auto& column = places.abilities;
        for (int i = 0; i < 3; ++i) {
            ends(true, 3, places.ability_x, column.y + 12 + i * 31 + 6, column.x + column.w - 2, places);
        }
    }
    ends(false,1,10,170,3+184-2);
    ends(false,3,10+2*124,170,3+377-2);
}
// While the game's panel slides in on the upper screen, the abilities follow it on our card, and the blue room beside the
// panel is never copied.
static void test_abilities_follow_the_sliding_panel() {
    namespace gear = viewer_party_equipment;
    constexpr uint32_t room = 0x00598a, panel_ground = 0x08b2b2, letter = 0xcbe3db;
    constexpr int panel_x = 137, letter_x = 154, letter_y = 95;
    viewer_law::Assets assets;
    const viewer_clan::DrawData draw_data{&assets};

    for (const int distance : {0, 2, 32, 96, 119}) {
        Canvas upper(ds_pixels, room);
        for (int y = 82; y < 184; ++y) {
            for (int x = panel_x + distance; x < 256; ++x) {
                upper[static_cast<size_t>(y * 256 + x)] = panel_ground;
            }
        }
        if (letter_x + distance < 256) {
            upper[static_cast<size_t>(letter_y * 256 + letter_x + distance)] = letter;
        }

        Canvas card(width * viewer_clan::height, 0x808080);
        gear::item_details(card, draw_data, gear::Tracker{}, upper.data(), true, 3, gear::State{});
        CHECK(std::count(card.begin(), card.end(), room) == 0);

        const int card_x = gear::usual_slots.ability_x + letter_x - panel_x + distance;
        const int card_y = gear::usual_slots.abilities.y + 12 + letter_y - 88;
        const bool on_card = letter_x + distance < 254;
        CHECK((card[static_cast<size_t>(card_y * width + card_x)] == letter) == on_card);
    }
}
// The word on the Help button is whole in every language, and all of the button can be clicked.
static void test_help_button_has_room_for_its_word() {
    constexpr uint32_t letter = 0xcfe7df;
    constexpr uint32_t button_white = 0xffffef;
    constexpr int word_x = 181;
    constexpr int right_end = 370;
    struct Word {
        int last_column;  // of the word on the DS
        int button_width; // on our page
    };
    constexpr Word english{200, 68}, spanish{208, 76}, french{235, 103};

    for (const Word& word : {english, spanish, french}) {
        Canvas lower(ds_pixels, 0xe7a634);
        lower[177 * 256 + 172] = 0;
        lower[182 * 256 + 169] = button_white;
        lower[181 * 256 + 176] = button_white;
        for (int x = word_x; x <= word.last_column; ++x) {
            lower[static_cast<size_t>(183 * 256 + x)] = letter;
        }

        Canvas card(static_cast<size_t>(width * viewer_clan::height), 0);
        viewer_clan::Layout hits;
        Painter{card, hits, nullptr}.draw_footer(lower.data(), true);
        CHECK(std::count(card.begin(), card.end(), letter) == word.last_column - word_x + 1);
        for (const int x : {right_end - word.button_width + 1, right_end - 2}) {
            const auto touched = viewer_clan::touch(hits, width, viewer_clan::height, x, 190);
            CHECK(touched.y >= 192 + 178 && touched.x >= Painter::HelpButton::ds_x);
        }
        CHECK(viewer_clan::touch(hits, width, viewer_clan::height, right_end - word.button_width - 1, 190).y < 0);
    }
}
int main(){
    test_help_button_has_room_for_its_word();
    test_inventory_gap_beside_long_name();
    test_inventory_keeps_whole_pictures();
    test_item_list_keeps_whole_pictures();
    test_inventory_keeps_whole_arrows();
    test_item_list_keeps_whole_arrows();
    test_item_list_keeps_element_signs();
    test_abilities_follow_the_sliding_panel();
    test_equipment_two_line_header();
    test_long_stat_label_stays_whole();
    test_equipment_stat_column();
    test_equipment_buttons();
    test_eligible_footer();
    test_equipment_slot_places();
    test_equipment_question();
    test_equipment_help();
    test_joined_description_lines_stand_on_one_row();
    test_long_kind_of_an_item_has_two_lines();
    test_values_of_a_wordy_item_find_room();
    test_effect_under_the_jobs_keeps_its_sign();
    test_kind_of_an_item_keeps_its_last_row();
    test_help_box_is_told_from_the_page();
    test_covered_part_is_drawn_again_after_a_change();
    test_help_stays_open_for_another_unit();
    test_longest_item_name_in_slots();
    test_whose_item_list();
    test_coming_in_is_not_leaving();
    test_item_list_leaves_a_battle();
    test_quick_b_and_a_in_a_battle();
    test_item_list_in_a_battle();
    test_party_equipment_owner();
    test_equipment_after_other_pages();
    test_job_page_of_common_items();
    test_job_table_keeps_accents();
    test_job_page_item_names();test_job_page_description();test_item_page_help();test_item_page_help_covers_whole_rows();test_item_page();test_was_label();test_item_words();
    test_equipment_category_edges();
    test_long_taught_ability();
    Canvas upper(ds_pixels,0x102030),lower(ds_pixels,0x304050);
    auto set=[](Canvas& c,int x,int y,uint32_t value){c[y*256+x]=value;};
    set(upper,60,4,0x0082a2);set(upper,200,4,0x00598a);set(upper,20,68,0x00ebdb);set(upper,44,70,0x3028aa);
    set(lower,70,39,0x3865ba);set(lower,200,39,0x3865ba);set(lower,64,110,0x203886);
    // DS columns of the corrected 16:9 picture (right of the centre: one column further right).
    set(lower,251,12,0xe7a634);set(lower,8,12,0);set(lower,247,12,0);
    set(lower,50,48,0xcfe7df);
    viewer_shop::Tracker shop;State state;
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(state.visible && state.page==Page::list && !state.hits.pieces.empty());
    const auto rendered=state.canvas;
    test_item_dialogs(rendered);
    {   // Spanish: the list panel ends two rows lower, with the description as much lower. The same card, pixel for pixel.
        const auto page=[&](int drop){
            Canvas s(ds_pixels,0x304050);
            for(const auto& p:std::array<std::array<int,3>,5>{{{70,39,0x3865ba},{200,39,0x3865ba},{251,12,0xe7a634},{8,12,0},{247,12,0}}})set(s,p[0],p[1],p[2]);
            set(s,23,43,0xff8600);
            for(int row=0;row<3;++row){for(int x=50;x<110;x+=3)set(s,x,44+18*row,0xcfe7df);set(s,170,44+18*row,0xcff7f7);}
            std::fill_n(s.begin()+(110+drop)*256,256,0x203886);std::fill_n(s.begin()+(111+drop)*256,256,0x0c0c24);
            std::fill_n(s.begin()+(113+drop)*256,256,0x140c0c);
            for(int x=6;x<120;x+=3)set(s,x,118+drop,0xcfe7df);                                    // its kind
            for(int k=0;k<3;++k)for(int y=0;y<12;++y)for(int x=8;x<200;x+=3)set(s,x,131+14*k+y+drop,0xcfe7df); // three lines
            for(int y=173;y<192;++y)for(int x=230;x<256;++x)set(s,x,y,y==173?0x652c0c:0xc06020+y);           // (B), always here
            return s;
        };
        State english,spanish,cut;
        english.update(upper.data(),page(0).data(),shop,nullptr);spanish.update(upper.data(),page(2).data(),shop,nullptr);
        CHECK(english.visible && english.has_whole_list && spanish.visible && spanish.has_whole_list && spanish.page==Page::list);
        CHECK(spanish.canvas==english.canvas && english.canvas!=rendered);
        CHECK(std::count(english.canvas.begin(),english.canvas.end(),0xc06020u+174)>10); // the button is on the card
        CHECK(viewer_shop::item_list_drop(page(0).data())==0 && viewer_shop::item_list_drop(page(2).data())==2);
        // Lines that stand lower in their panel (French, and English with its shorter panel): letters of 13 rows are whole
        // on the card, on their own rows, and leave no slice on the next line.
        const auto lines=[&](int lower_by){
            Canvas s=page(0);
            for(int y=128;y<173;++y)std::fill_n(s.begin()+y*256,230,0x304050);
            for(int k=0;k<3;++k)for(int y=0;y<13;++y)for(int x=8;x<200;x+=8)
                for(int i=0;i<4;++i)set(s,x+i,130+lower_by+14*k+y,y==0 || y==12?0x1c243c:0xcfe7df);
            State t;t.update(upper.data(),s.data(),shop,nullptr);CHECK(t.visible && t.has_whole_list);return t.canvas;
        };
        const auto straight=lines(0),low1=lines(1),low2=lines(2);
        for(int y=86;y<160;++y)for(int x=205;x<368;++x){
            CHECK(low1[y*width+x]==straight[(y-1)*width+x]);
            if(y>86)CHECK(low2[y*width+x]==straight[(y-2)*width+x]);
        }
        test_item_list_with_eight_kinds(upper,page(0),shop,english.canvas);
        // The accent on a capital letter, two rows above the line, is on the card: in the list and beside it.
        {   auto accent=page(0);set(accent,52,38,0xcfe7df);State a;a.update(upper.data(),accent.data(),shop,nullptr);
            int more=0;for(size_t i=0;i<a.canvas.size();++i)more+=a.canvas[i]!=english.canvas[i];
            CHECK(more==2 && a.canvas[static_cast<size_t>(72*width+43)]==Painter::gold && a.canvas[static_cast<size_t>(47*width+234)]==Painter::brown);
        }
        // The list on its way in is known by its rim and heading band, wherever the band starts in this language.
        for(const auto& band:std::array<std::array<int,2>,3>{{{3,10},{2,10},{4,6}}}){
            Canvas in(ds_pixels,0x3c65ba);const int y=60;
            std::fill_n(in.begin()+(y-1)*256,256,0x0c0c24);std::fill_n(in.begin()+y*256,256,0x75baef);
            for(int k=0;k<band[1];++k)std::fill_n(in.begin()+(y+band[0]+k)*256,256,0x0c1c86);
            CHECK(find_list_slide(in.data())==y-23);
        }
        auto other=page(2);std::fill_n(other.begin()+112*256,256,0x304050);
        cut.update(upper.data(),other.data(),shop,nullptr);CHECK(!cut.visible);
        // The pill at the bottom left is as wide as its words.
        const auto pill=[&](int end,int rim=255){
            Canvas s(ds_pixels,0xe7a634),c;viewer_clan::Layout h;
            for(int x:{4,20})set(s,x,179,0xffffef);
            for(int x:{2,18})set(s,x,179,0);
            for(int x=34;x<=end;x+=4)set(s,x,184,0xcfe7df);
            for(int x=2;x<=rim;++x)set(s,x,189,0xae5d14);
            if(rim<255)for(int x=rim+3;x<151;x+=4)set(s,x,184,0xcfe7df); // the description's last line right beside it
            viewer_clan::system_paper(nullptr,c);Painter{c,h,nullptr}.draw_button(s.data(),false);
            int ink=0;for(int x=0;x<width;++x)ink+=c[static_cast<size_t>((185+6)*width+x)]==0xcfe7df;
            return std::pair<int,int>{ink,static_cast<int>(viewer_clan::touch(h,width,viewer_clan::height,120,190).y)};
        };
        CHECK((pill(74).first==11 && pill(74).second<0));                 // 34..74: all of it in the old width
        CHECK((pill(102).first==18 && pill(102).second>=192+178));        // 34..102: none cut, and it can be touched there
        CHECK(pill(102,105).first==18 && pill(74,80).first==11);          // nothing of a line that stands beside it
    }
    Canvas dim(ds_pixels,0x82919a);
    state.update(dim.data(),dim.data(),shop,nullptr);
    CHECK(state.visible && state.canvas==rendered && state.hits.pieces.empty());
    for(unsigned i=0;i<=State::max_pictures_without_page;++i)state.update(dim.data(),dim.data(),shop,nullptr);
    CHECK(!state.visible && state.list_picture.empty());
    state.update(upper.data(),lower.data(),shop,nullptr);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,true);
    CHECK(!state.visible);
    set(upper,226,46,0x2c65be);set(upper,241,132,0x089e9e);
    set(lower,117,164,0x517155);set(lower,152,169,0x597d61);set(lower,217,160,0x517155);
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(!state.visible);
    set(upper,226,46,0);std::fill(lower.begin(),lower.end(),0u);
    set(lower,128,24,0x34beff);set(lower,240,24,0x34beff);
    set(lower,150,36,0x3c6dd7);set(lower,200,36,0x3c6dd7);
    set(lower,113,80,0x0c0c24);set(lower,114,80,0x34beff);
    CHECK(viewer_shop::item_info(lower.data()) && !is_info_in_place(lower.data())); // ten columns to go (4540): the numbers would be cut
    set(lower,103,80,0x0c0c24);set(lower,104,80,0x34beff);CHECK(is_info_in_place(lower.data()));
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(!state.visible); // Shop uses this same page.
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto write=[&](unsigned addr,unsigned value){
        std::memcpy(ram.data()+addr-viewer_shop::ram_base,&value,4);
    };
    const unsigned root[]={0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
                           0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    for(unsigned i=0;i<11;++i){
        write(0x02130fc8+4*i,0x02030000+0x100*i);write(0x02030000+0x100*i,root[i]);
    }
    set_open_part_count(write,11);
    write(0x02030000+5*0x100+0x7c,0x23);write(0x02030000+8*0x100+0x7c,0x49);link_menu(ram);
    constexpr unsigned list_state=0x02030000+7*0x100+0x78;
    // The list, its heading and its description: the places of the three in this memory.
    constexpr std::array<unsigned, 3> list_and_words{7, 9, 10};
    const auto set_page_state = [&](const auto& places, unsigned state_word) {
        for (const unsigned place : places) {
            write(0x02030000 + 0x100 * place + 0x78, state_word);
        }
    };
    // R was pressed and Item Info stands.
    const auto open_item_info = [&] {
        constexpr unsigned place = 11, object = 0x02030000 + 0x100 * place;
        write(viewer_parts::list + 4 * place, object);
        write(object, viewer_unit_pages::places[viewer_unit_pages::item_info].type);
        write(object + 0x78, 7);
        set_open_part_count(write, place + 1);
        link_menu(ram);
        write(viewer_unit_pages::item_use, 2);
    };
    // B: the page goes, with the list on its way out below it.
    const auto leave_item_info = [&] {
        set_page_state(std::array<unsigned, 1>{11}, 3);
        set_page_state(list_and_words, 0x127);
        write(viewer_unit_pages::item_use, 1);
    };
    write(list_state,3);CHECK(menu_owner(ram.data())==Owner::roster);        // after a visit: allocated, hidden (3104)
    for(unsigned v:{0x11fu,0x107u,7u,0x127u}){write(list_state,v);CHECK(menu_owner(ram.data())==Owner::item_list);}
    // Same inventory widgets nested below Change Equipment. Never hold the
    // roster over that menu, including after Back with those children alive.
    {
        auto gear=ram;
        auto put=[&](unsigned a,unsigned v){std::memcpy(gear.data()+a-viewer_shop::ram_base,&v,4);};
        constexpr unsigned slot=0x02031200,footer=0x02031300,list=0x02031400;
        for(int i=7;i<11;++i)put(0x02130fc8+4*(i+2),0x02030000+0x100*i);
        put(0x02130fc8+28,slot);put(0x02130fc8+32,footer);
        put(slot,0x021367e4);put(slot+8,list);put(footer,0x020deb14);
        put(list,0x020b31e8);put(list+0x9c,6);set_open_part_count(put,13);
        put(0x02030000+5*0x100+0x7c,0x20);link_menu(gear);
        CHECK(menu_owner(gear.data())==Owner::equipment);
        state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,gear.data());
        CHECK(!state.visible && !state.hold_previous_parent);
        const auto parent_footer=0x02030000+5*0x100,items=0x02030000+7*0x100;
        put(parent_footer+0x7c,0x20);put(items+0x78,0x107);
        CHECK(menu_owner(gear.data())==Owner::equipment); // Back slide from gear
        put(parent_footer+0x7c,0x23);put(items+0x78,3);
        CHECK(menu_owner(gear.data())==Owner::roster); // allocated, hidden
        put(items+0x78,0x107);
        CHECK(menu_owner(gear.data())==Owner::item_list); // opening via X
        put(items+0x78,7);
        CHECK(menu_owner(gear.data())==Owner::item_list); // open, including Sort
        put(items+0x78,3);
        CHECK(menu_owner(gear.data())==Owner::roster); // Back to party
    }
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(!state.visible && state.hold_previous_parent && state.hits.pieces.empty());
    Canvas slide=dim;
    for(int x:{30,90,230})set(slide,x,153,0x0c0c24);
    set(slide,30,154,0x71baeb);set(slide,230,154,0x6db6eb);
    for(int k=0;k<10;++k)for(int x:{30,90})set(slide,x,157+k,0x0c1c86); // the band is ten rows high
    CHECK(find_list_slide(slide.data())==131);
    // The page comes up with the game's list, before the first row of it can be read (2734-2742, French).
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(state.visible && !state.hold_previous_parent && state.coming==131 && state.hits.pieces.empty());
    CHECK(state.list_picture[45*256+50]!=0xcfe7df);
    set(slide,50,176,0xcfe7df);set(slide,210,176,0xcff7f7);
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(state.visible && state.coming==131 && state.list_picture[45*256+50]!=0xcfe7df);
    slide=dim;
    for(int x:{30,90,230})set(slide,x,132,0x0c0c24);
    set(slide,30,133,0x71baeb);set(slide,230,133,0x6db6eb);
    for(int k=0;k<10;++k)for(int x:{30,90})set(slide,x,136+k,0x0c1c86); // the band is ten rows high
    set(slide,50,155,0xcfe7df);set(slide,210,155,0xcff7f7);
    // Partial second row has real numeric ink, but a gold footer covers its icon.
    set(slide,209,174,0xcff7f7);set(slide,50,180,0xcfe7df);set(slide,31,178,0xffcf55);
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(state.visible && !state.hold_previous_parent && state.list_picture[45*256+50]==0xcfe7df && state.hits.pieces.empty());
    CHECK(state.list_moving && state.coming==110);
    CHECK(state.list_picture[70*256+50]==0 && state.list_picture[68*256+31]==0);
    CHECK(!is_row_uncovered(slide.data(),167));
    // A name-colored footer fragment cannot invent an item in an otherwise empty row.
    Canvas empty_row(ds_pixels,0x184159);set(empty_row,52,96,0xcfe7df);
    CHECK(!is_row_uncovered(empty_row.data(),93));set(empty_row,209,96,0xcff7f7);
    CHECK(is_row_uncovered(empty_row.data(),93));
    {   // The whole way in, as the DS has it from the third picture (2315-2324, first visit): the list's rows still to go,
        // the lower rim of the bar with the categories, how far the description's panel is under its place, the hint's dimming.
        State in=state;
        const int measured[][4]={{37,6,40,0},{22,9,32,0},{10,11,25,0},{0,13,19,0},{0,15,13,1},{0,17,9,1},{0,18,5,1},{0,19,3,1},{0,20,0,1}};
        const auto shade=[](uint32_t p,bool dimmed)->uint32_t{
            if(!dimmed)return p;
            return p==0x140c0c?0x080404u:p==0xcfe7df?0x5d6965u:p==0xff8600?0x753c00u:p==0x0c0c24?0u:p;
        };
        const auto at_card=[&](const State& s,int x,int y){return s.canvas[static_cast<size_t>(y*width+x)];};
        const auto bright=[&](const State& s,int y){int sum=0;for(int x=205;x<366;++x)for(int k=0;k<15;++k)sum+=static_cast<int>(at_card(s,x,y+k)&255u);return sum;};
        int last_words=1<<30;Canvas before;
        Canvas empty_page = in.canvas;
        viewer_clan::system_paper(nullptr, empty_page);
        viewer_clan::shell(empty_page);
        const auto has_empty_title_row = [&](const Canvas& page) {
            const auto first = page.begin() + 20 * width;
            return std::equal(first, first + 24 * width, empty_page.begin() + 20 * width);
        };
        {   // The title row at every height that the game's bar has on its way down: no part of it, and no blue ground.
            for (int rim_y = 4; rim_y <= bar_rest_y; ++rim_y) {
                Canvas low = slide; // the list on its way up, as above
                for (int x = 0; x < 256; ++x) {
                    low[static_cast<size_t>(rim_y * 256 + x)] = 0x140c0c;
                }
                std::fill_n(low.begin() + std::max(0, rim_y - 8) * 256 + 40, 20, 0xcfe7df);
                low[static_cast<size_t>(std::max(0, rim_y - 8) * 256 + 140)] = 0xff8600;
                State at_height = state;
                at_height.update(dim.data(), low.data(), shop, nullptr, nullptr, true, ram.data());
                CHECK(read_way_in(low.data()).bar_rim_y == rim_y && at_height.visible && at_height.coming == 110);
                const bool is_whole = rim_y >= 19;
                CHECK(has_empty_title_row(at_height.canvas) == !is_whole);
                if (is_whole) { // on its final place at once, not a row above it
                    CHECK(at_height.canvas[31 * width + 245] != empty_page[31 * width + 245]);
                    CHECK(at_height.canvas[30 * width + 245] == empty_page[30 * width + 245]);
                }
            }
        }
        for(const auto& m:measured){
            const bool dimmed=m[3]!=0;Canvas low=dim;
            const auto put=[&](int x,int y,uint32_t p){if(y>=0 && y<176)set(low,x,y,shade(p,dimmed));};
            if(!dimmed){
                for(int x:{30,90,230})put(x,22+m[0],0x0c0c24);
                put(30,23+m[0],0x71baeb);put(230,23+m[0],0x6db6eb);
                for(int k=0;k<10;++k)for(int x:{30,90})put(x,26+m[0]+k,0x0c1c86);
                put(50,45+m[0],0xcfe7df);put(210,45+m[0],0xcff7f7);put(22,45+m[0],0xffcf55);
            }
            for(int x=0;x<256;++x){
                put(x,m[1],0x140c0c);
                for(int y=113+m[2];y<176;++y)put(x,y,y==113+m[2]?0x140c0c:0x305969);
            }
            put(127,m[1],0);                                 // the shadow of the chosen icon, the first of eight
            for(int x=40;x<60;++x)put(x,m[1]-8,0xcfe7df);    // the category's name, row 12 at rest
            put(140,m[1]-8,0xff8600);                        // and the first picture beside it
            for(int x=20;x<60;x+=2)put(x,120+m[2],0xcfe7df); // the description's first line
            in.update(dim.data(),low.data(),shop,nullptr,nullptr,true,ram.data());
            if(dimmed && !in.coming){ // no window in this memory: the way in is asked of the card itself
                const auto way=read_way_in(low.data());
                CHECK(way.is_dimmed && way.bar_rim_y==m[1] && way.panel_rows_down==m[2] && way.is_moving()==(m[1]<20 || m[2]>2));
                in.draw_way_in({dim.data(),low.data(),shop,nullptr,nullptr,true,ram.data()},way);
            }
            CHECK(in.visible && in.coming==m[0] && in.hits.pieces.empty()==!dimmed);
            if (m[1] < bar_rest_y - 1) {
                CHECK(has_empty_title_row(in.canvas)); // the bar is still cut by the edge of the screen
            } else {
                const uint32_t first_light = at_card(in, 245, 31);
                CHECK(first_light != empty_page[31 * width + 245] && first_light != 0xff8600);
            }
            for(int y=0;y<20;++y)CHECK(before.empty() || at_card(in,245,y)==before[static_cast<size_t>(y*width+245)]);
            const int words=bright(in,65);CHECK(words<=last_words);
            if(m[2]<=40 && m[2]>19)CHECK(words<last_words);
            last_words=words;before=in.canvas;
        }
        // Already at rest: the settled page is drawn by update() itself.
        Canvas rest(ds_pixels,0);for(int x=0;x<256;++x){set(rest,x,20,0x140c0c);set(rest,x,115,0x140c0c);}
        CHECK(!read_way_in(rest.data()).is_moving() && read_way_in(rest.data()).panel_rows_down==2 && !read_way_in(dim.data()).is_moving());
    }
    {   // Behind the ninth of nine units (menu-au1t.bin, 4477-5235) the roster shines through the panel's last row in another
        // shade: the page was never read there, the first visit stayed on the hint's picture and the second without values.
        const auto page=[&](int picked_row,int rim=113,int drop=0){
            Canvas s=dim;
            for(int x:{30,90,230})set(s,x,22,0x0c0c24);
            set(s,30,23,0x71baeb);set(s,230,23,0x6db6eb);
            for(int k=0;k<10;++k)for(int x:{30,90})set(s,x,26+k,0x0c1c86);
            for(int x=20;x<236;++x)set(s,x,20,0x140c0c);
            for(int x=20;x<236;++x)set(s,x,111+drop,0x0c0c24);
            for(int x=0;x<256;++x)set(s,x,rim,0x140c0c);
            set(s,251,12,0xe7a634);set(s,8,12,0);set(s,247,12,0);set(s,64,110,0x344582);
            for(int row=0;row<4;++row){
                const bool up=row==picked_row;
                for(int x=50;x<100;x+=3){set(s,x,44+18*row,up?0xcf7900:0xcfe7df);set(s,x+1,44+18*row,up?0x1c1400:0x1c243c);}
                set(s,210,44+18*row,0xcff7f7);
            }
            set(s,23,43+18*std::max(0,picked_row),0xff8600);
            return s;
        };
        CHECK(!viewer_shop::item_list(page(-1).data()) && is_list_at_rest(page(-1).data()) && find_panel_growth(page(-1).data())==0);
        CHECK(!is_list_at_rest(dim.data()) && !is_list_at_rest(slide.data()));
        // The description comes up from below and passes the places it has in other languages: not at rest, nothing moved.
        for(int rim:{117,116,115,114})CHECK(!is_list_at_rest(page(-1,rim).data()) && find_panel_growth(page(-1,rim).data())==0);
        for(int drop:{1,2})CHECK(is_list_at_rest(page(-1,113+drop,drop).data()) && !is_list_at_rest(page(-1,114+drop,drop).data()) && find_panel_growth(page(-1,113+drop,drop).data())==drop);
        {State way;for(int rim:{115,114}){way.update(upper.data(),page(-1,rim).data(),shop,nullptr,nullptr,false,ram.data());CHECK(!way.has_whole_list);}}
        {auto low=page(-1);for(int x=60;x<140;++x)for(int y=17;y<41;++y)set(low,x,y,0x247d86);CHECK(!is_list_at_rest(low.data()));} // under a message
        set_page_state(list_and_words,7);
        {   // The bar is whole when the page has come to rest: the row gets brighter, and then stays as it is.
            Canvas low = page(-1);
            std::fill_n(low.begin() + 20 * 256, 256, 0x140c0c); // the rim goes from edge to edge
            std::fill_n(low.begin() + 12 * 256 + 40, 20, 0xcfe7df);
            low[12 * 256 + 140] = 0xff8600;
            State arriving = state;
            const auto red_of_icon = [&] {
                arriving.update(upper.data(), low.data(), shop, nullptr, nullptr, false, ram.data());
                CHECK(arriving.visible && arriving.page == Page::list && arriving.has_whole_list);
                return static_cast<int>(arriving.canvas[31 * width + 245] >> 16 & 255);
            };
            int last_red = red_of_icon();
            for (int picture = 2; picture <= 5; ++picture) {
                const int red = red_of_icon();
                CHECK(red > last_red);
                last_red = red;
            }
            CHECK(arriving.canvas[31 * width + 245] == 0xff8600 && red_of_icon() == last_red);
        }
        State shine;shine.update(dim.data(),page(-1).data(),shop,nullptr);
        CHECK(!shine.visible); // no owner: another page may look like this
        shine.reset();shine.update(upper.data(),page(-1).data(),shop,nullptr,nullptr,false,ram.data());
        CHECK(shine.visible && shine.page==Page::list && shine.has_whole_list && !shine.hits.pieces.empty() && !shine.native_pair);
        // An item is moved: its name in orange, in the row where the game has it, in the same picture.
        const auto orange=[&](int row){int n=0;for(int y=71+22*row;y<71+22*(row+1);++y)for(int x=37;x<147;++x)n+=shine.canvas[static_cast<size_t>(y*width+x)]==0xffa61c;return n;};
        for(int row=0;row<4;++row)CHECK(orange(row)==0);
        for(int up:{0,1,2,3,2}){
            shine.update(upper.data(),page(up).data(),shop,nullptr,nullptr,false,ram.data());
            for(int row=0;row<4;++row)CHECK((orange(row)>0)==(row==up));
        }
        shine.update(upper.data(),page(-1).data(),shop,nullptr,nullptr,false,ram.data());
        for(int row=0;row<4;++row)CHECK(orange(row)==0);
        // What cannot be read is held for a while, then both DS screens are shown until it can be read again.
        for(unsigned i=0;i<State::max_unread_pictures;++i){shine.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());CHECK(shine.visible && !shine.native_pair);}
        for(int i=0;i<200;++i){shine.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());CHECK(!shine.visible && shine.native_pair && !shine.hold_previous_parent);}
        shine.update(upper.data(),page(1).data(),shop,nullptr,nullptr,false,ram.data());
        CHECK(shine.visible && !shine.native_pair && orange(1)>0);
        CHECK(undimmed(0x081c24)==0x143c55); // the scroll bar's track is there under the first hint too
    }
    set_page_state(list_and_words,0x127);
    for(unsigned i=0;i<State::max_pictures_without_page+4;++i)state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(state.visible && state.hits.pieces.empty() && state.list_moving);
    set_page_state(list_and_words,3);
    open_item_info();
    state.update(upper.data(),lower.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(state.page==Page::abilities && !state.list_moving); // a settled page asks for no roster rows
    leave_item_info();
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(state.visible && state.list_moving);                // it leaves: the roster comes next
    CHECK(state.slide==0);                                    // from an ability page nothing slides
    {   // Back from the list itself: how far the game's list has gone down.
        State away=state;away.page=Page::list;away.has_whole_list=true;
        away.update(dim.data(),slide.data(),shop,nullptr,nullptr,false,ram.data());
        CHECK(away.visible && away.list_moving && away.slide==110);
        away.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
        CHECK(away.visible && away.slide==110);               // the list has left the screen, the page not yet
        auto info=ram;const uint32_t stays=7,two=2;        // R: the upper screen stays, and so does our page
        std::memcpy(info.data()+0x02030000+8*0x100+0x78-viewer_shop::ram_base,&stays,4);
        std::memcpy(info.data()+0x0213263c-viewer_shop::ram_base,&two,4);
        CHECK(viewer_unit_pages::items({info.data()}).open && !viewer_unit_pages::items({info.data()}).leaving);
        State beside=state;beside.page=Page::list;beside.has_whole_list=true;
        beside.update(dim.data(),slide.data(),shop,nullptr,nullptr,false,info.data());
        CHECK(beside.visible && beside.list_moving && beside.slide==0);
        away.reset();CHECK(away.slide==0);
        away=state;away.page=Page::none;away.has_whole_list=true;
        away.update(dim.data(),slide.data(),shop,nullptr,nullptr,false,ram.data());
        CHECK(away.slide==0);                                 // coming in is not leaving
    }
    Canvas floor=dim;
    set(floor,117,164,0x517155);set(floor,152,169,0x597d61);set(floor,217,160,0x517155);
    state.update(dim.data(),floor.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible && !state.hold_previous_parent && state.is_dismissed && !state.list_moving);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible);
    {   // A second visit with nothing opened in between: the page comes up with the list as it did the first time.
        State again=state;
        write(list_state,3);
        for(int i=0;i<3;++i){
            again.update(dim.data(),floor.data(),shop,nullptr,nullptr,true,ram.data());
            CHECK(!again.visible && !again.hold_previous_parent && !again.is_dismissed);
        }
        write(list_state,0x107);
        again.update(dim.data(),dim.data(),shop,nullptr,nullptr,true,ram.data());
        CHECK(!again.visible && again.hold_previous_parent);
        again.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
        CHECK(again.visible && again.coming==110);
        write(list_state,0x127);
    }
    set_open_part_count(write,7);
    CHECK(menu_owner(ram.data())==Owner::roster);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible);
    set_open_part_count(write,11);write(0x02130fc8,0xffffffffu);
    CHECK(menu_owner(ram.data())==Owner::unknown);
    write(0x021310a8,29);
    CHECK(menu_owner(ram.data())==Owner::unknown);
    Canvas dialog(ds_pixels,0),canvas;viewer_clan::Layout hits;
    const Rect box{13,18,228,68};
    for(int y=18;y<86;++y)std::fill_n(dialog.data()+y*256+13,229,0x247d86);
    set(dialog,20,74,0xffcf55);set(dialog,33,74,0xff4d0c);
    set(dialog,20,58,0x002445);set(dialog,33,58,0x1c243c);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.draw_message(dialog.data(),box,Page::sort);
    const auto default_highlight=canvas;
    CHECK(std::count(canvas.begin(),canvas.end(),0x9e3e19u)==1);
    auto yes=viewer_clan::touch(hits,width,viewer_clan::height,93,128);
    auto cancel=viewer_clan::touch(hits,width,viewer_clan::height,235,128);
    CHECK(yes.y>=192+52 && yes.y<192+68 && cancel.y>=192+68 && cancel.y<192+85);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.draw_message(dialog.data(),box,Page::sort,1);
    CHECK(canvas==default_highlight);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.draw_message(dialog.data(),box,Page::sort,0);
    const auto game_selected_yes=canvas;
    CHECK(game_selected_yes!=default_highlight); // The stock pixels still show Cancel.
    std::swap(dialog[58*256+33],dialog[74*256+33]);
    std::swap(dialog[58*256+20],dialog[74*256+20]);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.draw_message(dialog.data(),box,Page::sort);
    CHECK(canvas==game_selected_yes && std::count(canvas.begin(),canvas.end(),0x9e3e19u)==1);
    Canvas media(ds_pixels,0xe7a634);
    set(media,160,183,0);set(media,172,177,0);set(media,169,182,0xffffef);set(media,176,181,0xffffef);
    set(media,172,184,0xaeae96);set(media,186,182,0xcfe7df);
    viewer_clan::system_paper(nullptr,canvas);hits.pieces.clear();
    Painter{canvas,hits,nullptr}.draw_button(media.data(),true);
    const int face=302+(68-36)/2;
    CHECK(canvas[(185+7)*width+face+5]==0xaeae96);
    CHECK(canvas[(185+6)*width+face-6]==0xe7a634);
    set(media,169,182,0);hits.pieces.clear();Painter{canvas,hits,nullptr}.draw_button(media.data(),true);
    CHECK(hits.pieces.empty());
    std::fill(media.begin(),media.end(),0x3865ba);
    set(media,23,43,0xff8600);set(media,37,47,0xcf6013);set(media,52,47,0xcfe7df);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.draw_description(media.data(),{});
    CHECK(canvas[(48+8)*width+208+7]==0xcf6013);
    CHECK(canvas[(48+8)*width+228+6]==Painter::brown);
}
