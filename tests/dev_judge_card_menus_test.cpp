// The Judge card over a battle's menus goes away when the player goes on there (dev_judge_card_menus.hpp,
// dev_window_battle_update.hpp). Authored memory, no game data.
#include "dev_judge_card_menus.hpp"
#include "dev_window_battle_update.hpp"
#include "message_window_memory.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_judge_card;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

struct Menu {
    int width = 76;
    int rows = 3;
    int chosen_row = 0;
    int left = 180;
    int visible_rows = 3;
};

const Menu commands;
const Menu abilities{86, 2, 0, 170, 2};
const Menu items{118, 8, 4, 138, 5}; // a list that scrolls, on its last visible row

// The game's memory with menus and message windows in one list, as in a battle.
class BattleMemory {
public:
    void show(const std::vector<Menu>& menus, const std::vector<MessageWindow>& messages = {}) {
        std::vector<MessageWindow> places;
        for (const Menu& menu : menus) {
            MessageWindow place;
            place.box = {menu.left, 88, menu.width, 20 + 16 * menu.visible_rows};
            place.size = viewer_prompt::full;
            places.push_back(place);
        }
        places.insert(places.end(), messages.begin(), messages.end());
        memory_.open(places);
        for (size_t i = 0; i < menus.size(); ++i) {
            const uint32_t at = GameMemory::address(i);
            const auto rows = static_cast<uint32_t>(menus[i].rows);
            const auto chosen_row = static_cast<uint32_t>(menus[i].chosen_row);
            memory_.write(at + windows::self_offset, 0); // only a message window points to itself
            const auto visible_rows = static_cast<uint32_t>(menus[i].visible_rows);
            memory_.write(at + menu_rows_offset, rows | visible_rows << 8 | chosen_row << 16);
        }
    }

    // The pointer of a question that stands first in the list.
    void choose_answer(uint32_t answer) { memory_.write(GameMemory::address(0) + chosen_answer_offset, answer); }

    void break_list() { memory_.write(GameMemory::address(0), 0x1234); }

    // Leftovers in the band with an action's name look like the rows of a menu.
    void turn_into_name_band(size_t place) {
        const uint32_t at = GameMemory::address(place);
        memory_.write(at + windows::mode_offset, mode_name_band | windows::window_in_use);
    }

    void show_parts(const std::vector<uint32_t>& kinds) {
        constexpr uint32_t first_part = 0x02020000;
        constexpr uint32_t part_bytes = 0x100;
        constexpr uint32_t state_offset = 0x78;
        constexpr uint32_t state_at_rest = 7;
        memory_.write(viewer_parts::list_count, viewer_parts::places);
        for (uint32_t i = 0; i < viewer_parts::places; ++i) {
            const uint32_t part = first_part + i * part_bytes;
            const bool is_open = i < kinds.size();
            memory_.write(viewer_parts::list + 4 * i, is_open ? part : 0);
            memory_.write(part, is_open ? kinds[i] : 0);
            memory_.write(part + state_offset, state_at_rest);
        }
    }

    const uint8_t* bytes() const { return memory_.view().p; }

private:
    GameMemory memory_;
};

MessageWindow words(uint32_t phase) {
    MessageWindow window;
    window.box = {2, 4, 252, 56};
    window.size = viewer_prompt::full;
    window.phase = phase;
    return window;
}

MessageWindow question(uint32_t phase) {
    MessageWindow window = words(phase);
    window.has_answers = true;
    return window;
}

// What the real function needs of a window.
struct BattleWindow {
    const uint8_t* guest_ram = nullptr;
    bool law_open = false;
    struct {
        viewer_hud::Page page = viewer_hud::Page::battle;
    } hud;
    viewer_make_way::MakeWay make_way;
};

class Battle {
public:
    BattleMemory memory;
    BattleWindow window;

    Battle() { window.guest_ram = memory.bytes(); }

    void press_judge_key() { window.law_open = !window.law_open; }

    bool is_card_open_in_next_picture() {
        viewer_battle_update::close_judge_card_over_menus(&window, 1);
        return window.law_open;
    }
};

// A battle that has stood like this for a while, with the card just opened over it.
void open_card_over(Battle& battle, const std::vector<Menu>& menus, const std::vector<MessageWindow>& messages = {}) {
    battle.memory.show(menus, messages);
    battle.window.law_open = false;
    battle.is_card_open_in_next_picture();
    battle.press_judge_key();
    for (int picture = 0; picture < 100; ++picture) {
        CHECK(battle.is_card_open_in_next_picture());
    }
}

void a_moved_pointer_closes_the_card() {
    Battle battle;
    open_card_over(battle, {commands});
    Menu moved = commands;
    moved.chosen_row = 1;
    battle.memory.show({moved});
    CHECK(!battle.is_card_open_in_next_picture());
    CHECK(!battle.is_card_open_in_next_picture()); // it does not come back by itself
    battle.press_judge_key();
    CHECK(battle.is_card_open_in_next_picture());
    CHECK(battle.is_card_open_in_next_picture());
}

// The pointer stays on the last visible row then, and the rows move under it.
void a_scrolled_list_closes_the_card() {
    Battle battle;
    open_card_over(battle, {items});
    Menu scrolled = items;
    scrolled.chosen_row = 5;
    battle.memory.show({scrolled});
    CHECK(!battle.is_card_open_in_next_picture());
}

void another_menu_closes_the_card() {
    Battle battle;
    open_card_over(battle, {commands});
    battle.memory.show({commands, abilities});
    CHECK(!battle.is_card_open_in_next_picture());

    // The game often opens the next menu where the last one was in its memory.
    open_card_over(battle, {commands});
    battle.memory.show({abilities});
    CHECK(!battle.is_card_open_in_next_picture());

    open_card_over(battle, {}); // opened on the field, when the next unit's commands come
    battle.memory.show({commands});
    CHECK(!battle.is_card_open_in_next_picture());
}

// A menu slides in and out at the edge of the screen. That is the same menu, and the field after it hides nothing.
void a_menu_on_its_way_leaves_the_card() {
    Battle battle;
    open_card_over(battle, {commands});
    Menu leaving = commands;
    for (leaving.left = 196; leaving.left <= 256; leaving.left += 16) {
        battle.memory.show({leaving});
        CHECK(battle.is_card_open_in_next_picture());
    }
    battle.memory.show({});
    CHECK(battle.is_card_open_in_next_picture());
}

void help_over_a_menu_closes_the_card() {
    Battle battle;
    open_card_over(battle, {commands});
    battle.memory.show({commands}, {words(windows::phase_opening)});
    CHECK(!battle.is_card_open_in_next_picture());
}

// Speech, and the names of attacks in the enemy's turns.
void words_without_a_menu_leave_the_card() {
    Battle battle;
    open_card_over(battle, {});
    battle.memory.show({}, {words(windows::phase_opening)});
    CHECK(battle.is_card_open_in_next_picture());
    battle.memory.show({}, {words(windows::phase_message)});
    CHECK(battle.is_card_open_in_next_picture());
    battle.memory.show({});
    CHECK(battle.is_card_open_in_next_picture());
}

// The pointer of a question comes a few pictures after its words. Only when it moves has the player gone on.
void a_moved_answer_closes_the_card() {
    Battle battle;
    open_card_over(battle, {}, {question(windows::phase_message)});
    battle.memory.show({}, {question(windows::phase_question)});
    battle.memory.choose_answer(1);
    CHECK(battle.is_card_open_in_next_picture());
    battle.memory.choose_answer(0);
    CHECK(!battle.is_card_open_in_next_picture());
}

void view_law_closes_the_card() {
    Battle battle;
    open_card_over(battle, {});
    battle.memory.show_parts({law_strip_part});
    CHECK(!battle.is_card_open_in_next_picture());
    battle.press_judge_key();
    CHECK(battle.is_card_open_in_next_picture());
}

// The player's own target has a Back button until its preview comes. In the enemy's turns there are no buttons.
void only_the_players_preview_closes_the_card() {
    Battle battle;
    battle.memory.show_parts({button_part});
    open_card_over(battle, {});
    battle.memory.show_parts({attack_preview_part});
    CHECK(!battle.is_card_open_in_next_picture());

    battle.memory.show_parts({});
    open_card_over(battle, {});
    battle.memory.show_parts({attack_preview_part});
    CHECK(battle.is_card_open_in_next_picture());
}

void the_name_of_an_enemys_attack_leaves_the_card() {
    Battle battle;
    open_card_over(battle, {});
    battle.memory.show({commands});
    battle.memory.turn_into_name_band(0);
    CHECK(battle.is_card_open_in_next_picture());
}

// While the game changes its list, nothing is decided. The next sound picture is compared with the last one.
void a_list_in_change_decides_nothing() {
    Battle battle;
    open_card_over(battle, {commands});
    battle.memory.break_list();
    CHECK(battle.is_card_open_in_next_picture());
    battle.memory.show({commands});
    CHECK(battle.is_card_open_in_next_picture());
}

} // namespace

int main() {
    a_moved_pointer_closes_the_card();
    a_scrolled_list_closes_the_card();
    another_menu_closes_the_card();
    a_menu_on_its_way_leaves_the_card();
    help_over_a_menu_closes_the_card();
    words_without_a_menu_leave_the_card();
    a_moved_answer_closes_the_card();
    view_law_closes_the_card();
    only_the_players_preview_closes_the_card();
    the_name_of_an_enemys_attack_leaves_the_card();
    a_list_in_change_decides_nothing();
    std::puts("ok");
}
