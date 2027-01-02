// The order in which a battle's own pieces are drawn while the game's upper screen fades (dev_window_layers.hpp). The
// layers only note what they are asked to draw. Authored values, no game data.
#include "dev_window_layers.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

using viewer_clan_page::light_full;

constexpr int black = 0;
constexpr int width = 384;
constexpr int height = 216;

// What draw_battle_layers() asks a window for.
struct Window {
    int upper_light = light_full;
    int picture_light = light_full;
    viewer_hud::Tracker hud;
    viewer_layout::Options layout;
    viewer_names::Names names;
    viewer_battle_affinity::Box affinity_box;
    viewer_make_way::MakeWay make_way;
    viewer_roster::Card place_card;
    viewer_law::Assets law_assets;
    viewer_law::State law;
    viewer_law::ScreenLine law_line;
    viewer_broken::Cards law_cards;
    unsigned law_slide = 0;
    std::vector<uint32_t> law_card_px;
};

struct Canvas {
    int light = light_full;
    int opacity = viewer_layers::solid;
};

struct Layers {
    Canvas canvas;
    std::vector<std::string> drawn;

    void note(const std::string& name) {
        drawn.push_back(name + " " + std::to_string(canvas.light) + " " + std::to_string(canvas.opacity));
    }
    void field() { note("field"); }
    void plates() { note("plates"); }
    void helm() { note("helm"); }
    void queue() { note("queue"); }
    void part(const uint32_t*, const viewer_layout::Rect&) { note("part"); }
    void law_tab(const viewer_layout::Rect&, int, int) { note("law tab"); }
    void judge_card(int) { note("judge card"); }
    void cell(const viewer_layout::Rect&, uint32_t) { note("cell"); }
    template <class Draw> void inside(const viewer_layout::Rect&, Draw draw) { draw(); }
};

// Everything drawn over the field, with the canvas's light and opacity at that moment.
std::vector<std::string> drawn_with(Window& window) {
    viewer_hud::Plan plan;
    plan.queue = true;
    Layers layers;
    viewer_layers::draw_battle_layers(&window, layers, plan, width, height);
    CHECK(layers.canvas.light == light_full && layers.canvas.opacity == viewer_layers::solid);
    return layers.drawn;
}

using Drawn = std::vector<std::string>;

void pieces_stand_on_the_field() {
    Window window;
    CHECK((drawn_with(window) == Drawn{"plates 16 255", "queue 16 255"}));
}

// Half see-through: the field comes once more, over the finished pieces.
void field_covers_half_faded_pieces() {
    Window window;
    window.upper_light = light_full / 2;
    CHECK((drawn_with(window) == Drawn{"plates 16 255", "queue 16 255", "field 16 128"}));
}

// During an ability the upper screen stays black for a long time. Neither the pieces nor a second field are drawn then.
void nothing_is_drawn_for_a_black_upper_screen() {
    Window window;
    window.upper_light = black;
    CHECK(drawn_with(window).empty());
}

// The placing card does not belong to the upper screen's fade.
void placing_card_stays() {
    Window window;
    window.upper_light = black;
    window.place_card.slide = 1;
    CHECK((drawn_with(window) == Drawn{"part 16 255", "part 16 255"}));
}

// Both screens black: the pieces are as dark as the map, not see-through.
void pieces_go_dark_with_the_map() {
    Window window;
    window.upper_light = window.picture_light = black;
    CHECK((drawn_with(window) == Drawn{"plates 0 255", "queue 0 255"}));
}

} // namespace

int main() {
    pieces_stand_on_the_field();
    field_covers_half_faded_pieces();
    nothing_is_drawn_for_a_black_upper_screen();
    placing_card_stays();
    pieces_go_dark_with_the_map();
    std::puts("dev_window_battle_layers_test: ok");
    return 0;
}
