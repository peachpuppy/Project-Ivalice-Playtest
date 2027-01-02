#pragma once
#include "dev_system_slots.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_config.hpp"
#include "dev_system_fades.hpp"
#include "dev_config_opening.hpp"
#include <optional>

// The game's popups animate before they have any readable text. Only bridge
// those specific animations between recognized pages. Never reuse their input.
namespace viewer_system_transition {
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn System box right of the centre arrives one
// column further right than in the old picture (selection pip 189 -> 190, frame corner 181 -> 182).
enum class Page { none, menu, config, slots, cover, overlay, quick_save, wide_sheet };
constexpr int corner_left = 238; // Includes the outline of the expanding Main button rectangle.
constexpr int popup_left = 200;  // Nothing of either popup is drawn left of this, in any language.

// Where the drawn part of a popup's canvas begins: at `left`, or further left for a wider box.
inline int popup_start(const Canvas& canvas, int left) {
    const auto used = [&](int x) {
        for (int y = 0; y < 90; ++y) {
            if (canvas[y * viewer_clan::width + x] != viewer_system_menu::transparent) {
                return true;
            }
        }
        return false;
    };
    while (left > popup_left && used(left - 1)) {
        --left;
    }
    return left;
}

struct State {
    Page last = Page::none;
    int age = 0;
    int main_age = 100;
    int quick_row = -1;
    int slot_return_age = 150;
    // pictures shown with main_scene while the reopened Main Menu had no title yet (1: its box was still growing)
    int main_held = 0;
    bool quick_closing = false;
    bool quick_back = false;
    bool main_closing = false;
    Canvas previous;
    Canvas main_scene;
    bool main_back = false;  // the Main Menu closes because the player went back: no System card follows
    bool main_shown = false; // this picture shows the Main Menu's held picture (hold_main)
    viewer_config_opening::Motion config_motion;
    bool config_shown = false; // this overlay is the Config page: it may cover the whole picture, not only a corner
    Canvas main_wide;          // the menu in the pixels of the 16:9 picture
    Canvas main_fine;          // and of the enlarged one
    // The last boxes of another size (French, Spanish); 0 wide in English.
    viewer_clan::Rect main_box{};
    viewer_clan::Rect system_box{};
};

inline bool main_focus(const uint32_t* screen) {
    return at(screen, 218, 7) == red && at(screen, 250, 64) == red && at(screen, 224, 56) == 0xffffa6 &&
           at(screen, 216, 32) == 0 && at(screen, 226, 9) == 0x551c1c;
}

inline int quick_focus(const uint32_t* screen) {
    for (int row = 0; row < 3; ++row) {
        if (at(screen, 190, 16 + row * 16) == 0xffffa6) {
            return row;
        }
    }
    return -1;
}

// Identify an opening or closing box by its own midpoint and convex plain fill;
// the Main box and the three-command System box have different centres. The System
// box stands in the 256-wide centre. The Main box opens and closes at the edge of the
// 16:9 picture (dev_ui_windows.hpp): there `p` is the wide picture and `from` the
// column where its DS column 0 would be.
// The result is that fill; no width: no such box.
inline viewer_clan::Rect popup_fill(const uint32_t* picture, int centre_x, int centre_y, int stride = 256, int from = 0,
                                    int max_width = 82, int max_height = 69) {
    const auto is_fill = [&](int x, int y) { return (picture[y * stride + from + x] & 0xffffffu) == red; };
    if (from + centre_x >= stride || !is_fill(centre_x, centre_y)) {
        return {};
    }
    int left = centre_x;
    int right = centre_x;
    int top = centre_y;
    int bottom = centre_y;
    while (left > 0 && is_fill(left - 1, centre_y)) {
        --left;
    }
    while (from + right < stride - 1 && is_fill(right + 1, centre_y)) {
        ++right;
    }
    while (top > 0 && is_fill(centre_x, top - 1)) {
        --top;
    }
    while (bottom < 191 && is_fill(centre_x, bottom + 1)) {
        ++bottom;
    }
    if (std::abs(left + right - 2 * centre_x) > 3 || std::abs(top + bottom - 2 * centre_y) > 3 ||
        right - left > max_width || bottom - top > max_height) {
        return {};
    }
    return {left, top, right - left + 1, bottom - top + 1};
}

inline bool popup(const uint32_t* picture, int centre_x, int centre_y, int stride = 256, int from = 0) {
    return popup_fill(picture, centre_x, centre_y, stride, from).w > 0;
}

// The same for a box of another size.
inline viewer_clan::Rect popup_fill(const uint32_t* picture, const viewer_clan::Rect& box, int stride = 256,
                                    int from = 0) {
    if (!box.w) {
        return {};
    }
    const int centre_x = box.x + box.w / 2;
    const int centre_y = box.y + box.h / 2;
    for (int dx = -2; dx <= 0; ++dx) {
        for (int dy = -1; dy <= 0; ++dy) {
            if (const auto fill = popup_fill(picture, centre_x + dx, centre_y + dy, stride, from, box.w + 2, box.h + 4);
                fill.w) {
                return fill;
            }
        }
    }
    return {};
}

inline bool popup(const uint32_t* picture, const viewer_clan::Rect& box, int stride = 256, int from = 0) {
    return popup_fill(picture, box, stride, from).w > 0;
}

// Our System card beside the game's box while that opens or closes: as large a part of the card as `fill` is of the
// box. It grows from the middle of the box and shrinks into it, so it always covers it; coming from the Main Menu or
// going back there, it changes from and into that menu's place (`main_box`) instead.
inline viewer_clan::Rect card_step(const viewer_clan::Rect& fill, viewer_clan::Rect box, int stride,
                                   const viewer_clan::Rect* main_box = nullptr) {
    using viewer_clan::Rect;
    if (!box.w) {
        box = {180, 4, viewer_system_menu::system_width, 56};
    }
    const int side = (stride - 256) / 2;
    const int left = viewer_system_menu::card_left(box);
    const Rect card{left, 2, 371 - left, 87};
    const auto across = [&](int x, int round) { return (x * viewer_clan::width + round) / stride; };
    const auto down = [](int y, int round) { return (y * viewer_clan::height + round) / 192; };
    Rect start{across(box.x + box.w / 2 + side, 0) - 1, down(box.y + box.h / 2, 0) - 1, 2, 2};
    if (main_box) { // it stands at the edge of the 16:9 picture
        const int x = across(main_box->x + 2 * side, 0);
        const int y = down(main_box->y, 0);
        start = {x, y, across(main_box->x + main_box->w + 2 * side, stride - 1) - x,
                 down(main_box->y + main_box->h, 191) - y};
    }
    // The fill has a border of about 3 pixels on each side.
    const int part = std::min(1000, std::max((fill.w + 6) * 1000 / box.w, (fill.h + 6) * 1000 / box.h));
    const auto mix = [&](int a, int b, int round) { return (a * (1000 - part) + b * part + round) / 1000; };
    const int left_now = mix(start.x, card.x, 0);
    const int top_now = mix(start.y, card.y, 0);
    return {left_now, top_now, mix(start.x + start.w, card.x + card.w, 999) - left_now,
            mix(start.y + start.h, card.y + card.h, 999) - top_now};
}

// The open Main Menu of another size with the cursor on System; it stands `shift` further right in the centre crop.
inline bool main_focus(const uint32_t* screen, const viewer_system_menu::Commands& commands, int shift) {
    const int x = commands.box.x + shift + 1; // its dark outline
    if (!commands.other_main() || commands.row != 2 || x < 0 || x + 44 > 256) {
        return false;
    }
    if (at(screen, x, 32) != 0 || at(screen, x + 1, 32) != 0xef6545 || at(screen, x + 2, 7) != red ||
        at(screen, x + 8, 56) != 0xffffa6) {
        return false;
    }
    for (int row = 6; row < 13; ++row) {
        for (int column = x + 6; column < x + 40; ++column) {
            if (at(screen, column, row) == 0x551c1c) {
                return true; // its title is there
            }
        }
    }
    return false;
}

inline void capture_main_corner(const uint32_t* wide, int stride, Canvas& scene) {
    // Keep the normal map renderer alive under this corner. Presenting the raw
    // wide map full screen would reintroduce its relocated edge icons.
    constexpr int width = viewer_clan::width;
    constexpr int height = viewer_clan::height;
    scene.assign(width * height, viewer_system_menu::transparent);
    for (int y = 0; y < 90; ++y) {
        const auto* row = wide + ((2 * y + 1) * 192 / (2 * height)) * stride;
        for (int x = corner_left; x < width; ++x) {
            scene[y * width + x] = row[(2 * x + 1) * stride / (2 * width)];
        }
    }
}

// The held Main Menu goes back into the 16:9 picture itself, pixel for pixel. Our canvas is 384 wide and the picture
// 342: drawn from the canvas its letters changed for as long as it was held. Only the menu's own box is held, so
// whatever moves beside it on the map keeps moving. `scale`: 1, or the enlarged picture's.
inline viewer_clan::Rect main_place(const State& state) {
    return state.main_box.w ? state.main_box : viewer_clan::Rect{172, 4, viewer_system_menu::main_width, 65};
}

inline void hold_main(const State& state, Canvas& menu, uint32_t* picture, int width, int scale = 1) {
    if (!picture || width <= 256 * scale) {
        return;
    }
    const auto box = main_place(state); // it stands at the edge of the 16:9 picture
    const int left = box.x * scale + width - 256 * scale;
    const int wide = box.w * scale;
    const int top = box.y * scale;
    const int rows = box.h * scale;
    if (left < 0 || wide <= 0 || left + wide > width || top < 0 || rows <= 0 || top + rows > 192 * scale) {
        return;
    }
    const auto row = [&](int y) { return picture + static_cast<size_t>(top + y) * width + left; };
    if (state.main_age == 0 && !state.main_shown) {
        menu.resize(static_cast<size_t>(wide) * rows);
        for (int y = 0; y < rows; ++y) {
            std::copy_n(row(y), wide, menu.begin() + static_cast<ptrdiff_t>(y) * wide);
        }
    } else if (state.main_shown && menu.size() == static_cast<size_t>(wide) * rows) {
        for (int y = 0; y < rows; ++y) {
            std::copy_n(menu.begin() + static_cast<ptrdiff_t>(y) * wide, wide, row(y));
        }
    }
}

// The ages of State count pictures. A page that was on the screen this short a time ago can still be the one before.
constexpr int menu_is_recent = 18;
constexpr int menu_fade_is_recent = 32;
constexpr int slots_are_recent = 140;
// Between two boxes the game shows a few pictures of bare map.
constexpr int short_gap = 6;
// No such page: far above every limit.
constexpr int never_slots = 150;
constexpr int never_main = 100;

// The pictures of this moment and what a page is drawn with.
struct Scene {
    const uint32_t* upper;
    const uint32_t* lower;
    const uint32_t* wide;
    int stride;
    const DrawData& draw;
    const uint32_t* parchment;
};

// A real Save/Load transition temporarily has no wide surface during
// the black hold. Keep its return direction, but expose no old picture
// or controls during the gap. Any other scene clears this knowledge.
inline Page step_without_wide_picture(State& state, Page settled, const uint32_t* lower, Layout& hits) {
    const bool is_black =
        at(lower, 2, 31) == 0 && at(lower, 2, 169) == 0 && at(lower, 128, 96) == 0 && at(lower, 250, 190) == 0;
    if (state.slot_return_age < slots_are_recent && is_black) {
        ++state.slot_return_age;
        state.last = Page::none;
        state.previous.clear();
        hits.pieces.clear();
        return Page::none;
    }
    State fresh;
    fresh.main_scene = std::move(state.main_scene);
    fresh.main_wide = std::move(state.main_wide);
    fresh.main_fine = std::move(state.main_fine); // for B from System
    fresh.main_box = state.main_box;
    state = std::move(fresh);
    return settled;
}

// The way the player goes, and the boxes of another size, while memory has them.
inline void note_commands(State& state, const viewer_system_menu::Commands& commands) {
    if (commands.main) {
        state.main_back = commands.back && !commands.opening; // a new window can still have an old answer
        state.main_box = commands.other_main() ? commands.box : viewer_clan::Rect{};
    }
    if (commands.system) {
        state.system_box = commands.other_system() ? commands.box : viewer_clan::Rect{};
    }
}

// A complete page of ours is on the canvas: remember it for the pictures after it.
inline Page keep_settled_page(State& state, Page settled, const uint32_t* lower,
                              const viewer_system_menu::Commands& commands, const viewer_system_slots::State& slots,
                              Canvas& canvas, Layout& hits) {
    state.slot_return_age = settled == Page::slots ? 0 : never_slots;
    // An answer was chosen: the game takes its pointer away some pictures before the question goes.
    if (settled == Page::slots && slots.answer_was_chosen && state.last == Page::slots && !state.previous.empty()) {
        hits.pieces.clear();
        canvas = state.previous;
        return Page::cover;
    }
    state.previous = canvas;
    state.last = settled;
    state.age = 0;
    state.main_age = never_main;
    state.quick_closing = false;
    state.quick_back = false;
    if (settled == Page::menu) {
        state.quick_row = state.system_box.w ? commands.row : quick_focus(lower);
    }
    return settled;
}

// The open Main Menu with the cursor on System: the last picture before the System menu. True: it is there.
inline bool keep_main_menu(State& state, const Scene& scene, const viewer_system_menu::Commands& commands) {
    if (!main_focus(scene.lower) && !main_focus(scene.lower, commands, (scene.stride - 256) / 2)) {
        return false;
    }
    if (state.main_age != 1 || state.main_scene.empty()) {
        capture_main_corner(scene.wide, scene.stride, state.main_scene);
    }
    state.main_age = 0;
    state.main_closing = false;
    state.main_held = 0;
    state.last = Page::none;
    state.age = 0;
    return true;
}

// The pages that move or fade as a whole. No value: none of them is on the screen.
//
// The Config page grows and shrinks with the game's boxes. Once it has been complete, only a box that is
// really closing brings it back: a complete page without its own colours is a fade, which stays the game's.
inline std::optional<Page> draw_moving_page(State& state, const Scene& scene,
                                            const viewer_system_menu::Commands& commands,
                                            const viewer_system_slots::State& slots, viewer_shop::Ram ram,
                                            Canvas& canvas, Layout& hits) {
    const auto& config = state.config_motion.boxes_to_draw();
    if (config.is_moving() || (config.is_whole() && state.last != Page::config)) {
        if (viewer_config_opening::draw_page(ram, config, {scene.wide, scene.stride}, scene.parchment, scene.draw,
                                             canvas)) {
            state.config_shown = true;
            return config.is_whole() ? Page::cover : Page::overlay;
        }
    }
    const viewer_slot_pages::Page& slot_page = slots.memory.now;
    if (slot_page.kind != viewer_slot_pages::Kind::none && slot_page.light > 0 && !slot_page.is_fully_lit()) {
        state.slot_return_age = 0;
        fading_slots(slot_page, scene.upper, scene.lower, scene.wide, scene.stride, scene.parchment, scene.draw, canvas,
                     hits);
        return Page::cover;
    }
    if (state.slot_return_age > slots_are_recent && (state.last != Page::menu || state.age > menu_fade_is_recent)) {
        return std::nullopt;
    }
    if (const int level = quick_fade(scene.lower)) {
        fading_quick(scene.lower, level, canvas, scene.draw, hits);
        return Page::overlay;
    }
    for (int level = 1; level < 16 && commands.other_system(); ++level) {
        if (viewer_system_menu::drawn(scene.lower, commands,
                                      [level](uint32_t colour) { return shade(colour, level); })) {
            fading_quick(scene.lower, level, canvas, scene.draw, hits, commands.box);
            return Page::overlay;
        }
    }
    return std::nullopt;
}

// The game's two boxes while they grow or shrink, still without text, and which menu was there just before.
struct GrowingBoxes {
    viewer_clan::Rect system_fill{}; // the red inside of the System menu's box
    bool has_main = false;
    bool was_main = false;
    bool was_system = false;

    bool has_system() const { return system_fill.w > 0; }
};

inline GrowingBoxes find_growing_boxes(const State& state, const Scene& scene) {
    GrowingBoxes boxes;
    boxes.was_main = state.main_age <= menu_is_recent;
    boxes.was_system = state.last == Page::menu && state.age <= menu_is_recent;
    if (state.system_box.w) {
        boxes.system_fill = popup_fill(scene.lower, state.system_box);
    } else {
        boxes.system_fill = popup_fill(scene.lower, 215, 32);
        if (!boxes.has_system()) {
            boxes.system_fill = popup_fill(scene.lower, 216, 32);
        }
    }
    const int right_part = scene.stride - 256;
    boxes.has_main = state.main_box.w ? popup(scene.wide, state.main_box, scene.stride, right_part)
                                      : popup(scene.wide, 210, 35, scene.stride, right_part) ||
                                            popup(scene.wide, 212, 36, scene.stride, right_part);
    return boxes;
}

inline Page show_main_menu(State& state, Canvas& canvas) {
    canvas = state.main_scene;
    state.main_shown = true;
    return Page::overlay;
}

// The Main Menu's picture stays while its box shrinks, grows again or waits for its title.
inline std::optional<Page> hold_main_menu(State& state, const GrowingBoxes& boxes,
                                          const viewer_system_menu::Commands& commands, Canvas& canvas) {
    if (boxes.was_main && boxes.has_main) {
        state.main_closing = true;
    }
    // Between the two boxes the game shows some pictures of bare map. While it is already opening the System window
    // the Main Menu's picture stays until that box shows; without that window (B, another page) only the short hold.
    const bool is_gap = boxes.was_main && state.main_closing && !boxes.has_system() &&
                        (state.main_age <= short_gap || (commands.system && commands.opening));
    // After B in the Main Menu the game's own box shrinks, as it does with the cursor on another row.
    if ((boxes.was_main || boxes.was_system) && !state.main_back && !state.main_scene.empty() &&
        (boxes.has_main || is_gap)) {
        state.main_held = 1;
        return show_main_menu(state, canvas);
    }
    // Reopened after System, the game's Main Menu is complete for one picture before its title is there.
    if (state.main_held > 0 && state.main_held < 3 && commands.main && commands.open && !state.main_scene.empty()) {
        ++state.main_held;
        return show_main_menu(state, canvas);
    }
    state.main_held = 0;
    return std::nullopt;
}

// Our System card grows and shrinks with the game's box.
inline std::optional<Page> move_system_card(State& state, const GrowingBoxes& boxes,
                                            const viewer_system_menu::Commands& commands, int stride, Canvas& canvas) {
    if (boxes.was_system && boxes.has_system()) {
        state.quick_closing = true;
    }
    // After B some pictures of bare map come before the Main Menu grows: its picture is back at once.
    const bool is_back_to_main = boxes.was_system && state.quick_back && !state.main_scene.empty();
    if (is_back_to_main && state.quick_closing && !boxes.has_system() &&
        (state.age <= short_gap || (commands.main && commands.opening))) {
        state.main_held = 1;
        return show_main_menu(state, canvas);
    }
    const bool was_config = state.last == Page::config && state.age <= menu_is_recent;
    const bool is_expected =
        boxes.was_main || boxes.was_system || state.slot_return_age <= slots_are_recent || was_config;
    if (!is_expected || !boxes.has_system()) {
        return std::nullopt;
    }
    const bool is_from_main = !boxes.was_system && boxes.was_main && !state.main_scene.empty();
    // Before the box grows it is a single dot for some pictures. Our card would stand there as a small oval.
    const bool is_dot = boxes.system_fill.w == 1 && boxes.system_fill.h == 1;
    if (is_dot && !is_from_main && !is_back_to_main) {
        return Page::none;
    }
    const viewer_clan::Rect main_menu = main_place(state);
    viewer_system_menu::moving_card(canvas, card_step(boxes.system_fill, state.system_box, stride,
                                                      is_from_main || is_back_to_main ? &main_menu : nullptr));
    return Page::overlay;
}

// Once for each picture. `settled`: the complete page on the canvas, or none. Returns what the window shows.
inline Page step(State& state, Page settled, const uint32_t* upper, const uint32_t* lower, const uint32_t* wide,
                 int stride, Canvas& canvas, Layout& hits, const DrawData& draw, const uint32_t* parchment,
                 viewer_system_menu::Commands commands = {}, const viewer_system_slots::State& slots = {},
                 viewer_shop::Ram ram = {}) {
    state.main_shown = false;
    state.config_shown = false;
    if (!lower || !upper) {
        state = {};
        return settled;
    }
    if (!wide || stride <= 256 || stride > 448) {
        return step_without_wide_picture(state, settled, lower, hits);
    }
    const Scene scene{upper, lower, wide, stride, draw, parchment};
    note_commands(state, commands);
    if (state.slot_return_age < never_slots) {
        ++state.slot_return_age;
    }
    if (settled != Page::none) {
        return keep_settled_page(state, settled, lower, commands, slots, canvas, hits);
    }
    hits.pieces.clear();
    if (state.main_age < never_main) {
        ++state.main_age;
    }
    if (keep_main_menu(state, scene, commands)) {
        return Page::none;
    }
    if (state.age < 200) {
        ++state.age;
    }
    if (const auto moving = draw_moving_page(state, scene, commands, slots, ram, canvas, hits)) {
        return *moving;
    }
    const GrowingBoxes boxes = find_growing_boxes(state, scene);
    if (commands.system) {
        state.quick_back = commands.back; // the window is gone one picture before its box
    }
    if (const auto held = hold_main_menu(state, boxes, commands, canvas)) {
        return *held;
    }
    if (const auto moved = move_system_card(state, boxes, commands, stride, canvas)) {
        return *moved;
    }
    if (state.age > 100) {
        state.last = Page::none;
        state.previous.clear();
    }
    return Page::none;
}

} // namespace viewer_system_transition
