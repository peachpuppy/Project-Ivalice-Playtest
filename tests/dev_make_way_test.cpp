// What we add to a battle makes way for the game's own windows (dev_make_way.hpp). Authored memory and plans, no game data.
#include "dev_make_way.hpp"
#include "message_window_memory.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_make_way;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr int side_width = 43; // of the 16:9 picture, beside the DS screen
const viewer_clan::Rect help_box{2, 4, 252, 56};

// A battle in a window of 1368 x 768: four window pixels for each of the game's.
viewer_hud::Plan battle() {
    viewer_hud::Plan plan;
    plan.wide = plan.anchor = {0, 0, 1368, 768};
    plan.base.main = {4 * side_width, 0, 1024, 768};
    plan.ds = 4000;
    plan.queue = true;
    plan.queue_area = {0, 40, 4 * 30, 80};
    plan.panels[0] = {0, 140, 4 * 80, 120}; // the label under the queue
    plan.helm = {4 * (side_width + 201), 0, 76, 76};
    plan.law_home = {400, 90, 888, 300};
    return plan;
}

windows::MessageWindow game_window(const viewer_clan::Rect& box, int size, uint32_t phase) {
    windows::MessageWindow window;
    window.box = box;
    window.size = size;
    window.phase = phase;
    return window;
}

viewer_hud::UiLayout moved(const viewer_hud::UiGroup& group) {
    viewer_hud::UiLayout layout;
    layout.valid = true;
    layout.extra = side_width;
    layout.g[0] = group;
    layout.n = 1;
    return layout;
}

void see(MakeWay& way, const std::vector<windows::MessageWindow>& list, const viewer_hud::UiLayout& layout = {}) {
    GameMemory memory;
    memory.open(list);
    const viewer_hud::Plan plan = battle();
    way.step(places_of_ours(plan), find_windows(memory.view(), layout, plan));
}

// The Help opens over the label and the Judge button: both go evenly and are gone before the box is as large as that. They
// come back when the box has shrunk away from them, never over its words. The queue, which it does not touch, stays.
void help_box_sends_away_what_it_touches() {
    constexpr int most_in_a_picture = 64;
    MakeWay way;
    int last = 255;
    for (const int size : {768, 1536, 2304, 3072}) {
        see(way, {game_window(help_box, size, windows::phase_opening)});
        CHECK(way.opacity(unit_label) < last && last - way.opacity(unit_label) <= most_in_a_picture);
        CHECK(way.opacity(unit_label) == way.opacity(judge_button) && way.opacity(turn_queue) == 255);
        last = way.opacity(unit_label);
    }
    CHECK(way.is_gone(unit_label) && way.is_covered(law_card));
    for (int picture = 0; picture < 100; ++picture) {
        see(way, {game_window(help_box, viewer_prompt::full, windows::phase_message)});
        CHECK(way.is_gone(unit_label) && way.is_gone(judge_button));
    }
    for (const int size : {3328, 2560}) { // still seen over the label
        see(way, {game_window(help_box, size, windows::phase_message)});
        CHECK(way.is_gone(unit_label) && way.is_gone(judge_button));
    }
    for (const int size : {1792, 1024, 256}) {
        see(way, {game_window(help_box, size, windows::phase_message)});
        CHECK(way.opacity(unit_label) > last && way.opacity(unit_label) - last <= most_in_a_picture);
        last = way.opacity(unit_label);
    }
    see(way, {});
    see(way, {});
    CHECK(way.opacity(unit_label) == 255 && way.opacity(judge_button) == 255 && !way.is_covered(law_card));
}

// What is gone is out of the plan: it is not drawn, and a click goes to the game's window.
void what_is_gone_takes_no_click() {
    MakeWay way;
    for (int picture = 0; picture < fade_pictures; ++picture) {
        see(way, {game_window(help_box, viewer_prompt::full, windows::phase_message)});
    }
    viewer_hud::Plan plan = battle();
    CHECK(plan.on_panel(20, 160) && plan.helm.contains(980, 10));
    way.leave_out_what_is_gone(plan);
    CHECK(!plan.on_panel(20, 160) && !plan.helm.contains(980, 10) && plan.queue);
}

// A speech balloon at the left edge covers the queue, already while it slides in and is partly outside the screen. The one
// at the right edge does not reach it: it counts where the wide picture has moved it, not at its place on the DS.
void speech_at_the_left_sends_the_queue_away() {
    struct Speech {
        viewer_clan::Rect box;
        int move;
        bool covers_queue;
    };
    for (const Speech& speech : {Speech{{-77, 18, 197, 64}, -side_width, true}, Speech{{0, 18, 197, 64}, -side_width, true},
                                 Speech{{0, 18, 249, 64}, side_width, false}}) {
        const viewer_clan::Rect& box = speech.box;
        const viewer_hud::UiGroup drawn{box.x, box.y, box.x + box.w - 1, box.y + box.h - 1, speech.move};
        MakeWay way;
        for (int picture = 0; picture < fade_pictures; ++picture) {
            see(way, {game_window(box, viewer_prompt::full, windows::phase_opening)}, moved(drawn));
        }
        CHECK(way.is_gone(turn_queue) == speech.covers_queue);
    }
}

void help_can_hide_the_hint_without_hiding_the_button() {
    const auto plan = battle();
    const auto places = places_of_ours(plan);
    const Rect label = places[judge_hint];
    CHECK(label.w > 0 && label.h > 0);
    MakeWay way;
    for (int picture = 0; picture < fade_pictures; ++picture) {
        way.step(places, {GameWindow{label}});
        CHECK(way.is_covered(judge_hint));
        CHECK(!way.is_covered(judge_button) && !way.is_covered(law_card));
    }
    auto visible = plan;
    way.leave_out_what_is_gone(visible);
    CHECK(visible.helm == plan.helm);
    way.step(places, {});
    CHECK(!way.is_covered(judge_hint));
}

// The hint's place is as wide as L3 and the longest word beside it, up to its first column.
void a_message_at_the_hints_edge_hides_it() {
    const auto plan = battle();
    const Rect hint = viewer_card_hint::battle_box(plan);
    CHECK(places_of_ours(plan)[judge_hint] == hint);
    MakeWay way;
    way.step(places_of_ours(plan), {GameWindow{{hint.x - 10, hint.y, 11, hint.h}}});
    CHECK(way.is_covered(judge_hint));
    CHECK(!way.is_covered(judge_button) && !way.is_covered(law_card));
    way.step(places_of_ours(plan), {GameWindow{{hint.x - 10, hint.y, 10, hint.h}}});
    CHECK(!way.is_covered(judge_hint));
}

// Only what is on its way gets the map laid over it.
void only_what_is_on_its_way_is_faded() {
    MakeWay way;
    int calls = 0;
    const auto count = [&](const Rect&, int opacity) {
        ++calls;
        CHECK(opacity > 0 && opacity < 255);
    };
    way.fade(battle(), count);
    CHECK(calls == 0);
    see(way, {game_window(help_box, 768, windows::phase_opening)});
    way.fade(battle(), count);
    CHECK(calls == 2); // the label and the Judge button
}

} // namespace

// The settings of Config in a battle, a menu window with four rows. In Spanish the box begins on column 19 and reaches the
// turn number at the label's end; in English it begins further right.
void config_sends_the_label_away() {
    const viewer_clan::Rect spanish{19, 24, 218, 81}, narrow{40, 24, 176, 81};
    viewer_hud::Plan plan = battle();
    const int number_end = 4 * (side_width + 24); // of the label with its number, on column 24 of the DS screen
    plan.panels[0] = {0, 140, number_end, 60};
    const auto see_config = [&](MakeWay& way, const viewer_clan::Rect& box, int size) {
        GameMemory memory;
        memory.open({game_window(box, size, windows::phase_opening)});
        const uint32_t window = GameMemory::address(0);
        memory.write(window + windows::self_offset, window + 0x960); // a menu does not point to itself
        memory.write(window + viewer_config_opening::window_rows, 0x0404);
        way.step(places_of_ours(plan), find_windows(memory.view(), {}, plan));
    };
    MakeWay way;
    int last = 255;
    for (const int size : {768, 1536, 2304, 3072}) {
        see_config(way, spanish, size);
        CHECK(way.opacity(unit_label) < last && way.opacity(turn_queue) == 255);
        last = way.opacity(unit_label);
    }
    CHECK(way.is_gone(unit_label)); // two pictures before the box is whole
    for (const int size : {viewer_prompt::full, 3328, 1792, 256}) { // on its way out nothing comes back over it
        see_config(way, spanish, size);
        CHECK(way.is_gone(unit_label));
    }
    for (int picture = 0; picture < fade_pictures; ++picture) {
        CHECK(way.opacity(unit_label) < 255);
        see_config(way, spanish, 0);
        CHECK(way.opacity(unit_label) > last);
        last = way.opacity(unit_label);
    }
    CHECK(way.opacity(unit_label) == 255);
    for (int picture = 0; picture < fade_pictures; ++picture) {
        see_config(way, narrow, viewer_prompt::full);
        CHECK(way.opacity(unit_label) == 255);
    }
}

// L3 opens the card and closes it again. The old words fade out while it begins to slide, and the new ones come when it
// rests. They never change while they can be read.
void the_hint_changes_its_words_unseen() {
    using viewer_card_hint::Action;
    HintFade hint;
    CHECK(hint.opacity() == 255 && hint.action() == Action::judge);
    for (const Action wanted : {Action::close, Action::judge}) {
        const Action old = hint.action();
        for (int picture = fade_pictures - 1; picture >= 0; --picture) { // the card slides
            hint.step(false, wanted);
            CHECK(hint.action() == old && hint.opacity() == 255 * picture / fade_pictures);
        }
        hint.step(false, wanted);
        CHECK(hint.opacity() == 0);
        for (int picture = 1; picture <= fade_pictures; ++picture) { // it rests
            hint.step(true, wanted);
            CHECK(hint.action() == wanted && hint.opacity() == 255 * picture / fade_pictures);
        }
    }
    hint.step(true, Action::close); // without a slide between them the old words go first as well
    CHECK(hint.action() == Action::judge && hint.opacity() < 255);
}

int main() {
    the_hint_changes_its_words_unseen();
    config_sends_the_label_away();
    a_message_at_the_hints_edge_hides_it();
    help_can_hide_the_hint_without_hiding_the_button();
    help_box_sends_away_what_it_touches();
    what_is_gone_takes_no_click();
    speech_at_the_left_sends_the_queue_away();
    only_what_is_on_its_way_is_faded();
    std::puts("ok");
}
