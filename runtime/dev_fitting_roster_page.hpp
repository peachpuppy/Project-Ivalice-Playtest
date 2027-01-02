#pragma once
// The first page of the Fitting Room, where a unit is chosen: the party in the room, and the unit's values, equipment
// and abilities. Called by dev_fitting_cards.hpp.
#include "dev_fitting_drawing.hpp"
#include <algorithm>
#include <array>
#include <string>

namespace viewer_fitting_cards {

// Keep the roster, stats and ability columns fixed as party members change.
constexpr int roster_top = 4, roster_bottom = 213, roster_footer = roster_bottom - 18;
constexpr Rect roster_scene{91, 0, 158, 131};
constexpr int roster_scene_x = 14, roster_scene_y = 36;

inline void draw_roster_picture(Canvas& canvas, const uint32_t* lower, Layout* hits = nullptr) {
    // Keep the party at native size. The native back control covers a corner of
    // the scene; it has its own control in the footer, so leave it out here.
    constexpr Rect scene = roster_scene;
    for (int row = 0; row < scene.h; ++row) {
        const int inset = viewer_clan::rounded_inset(row, scene.h, viewer_clan::card_inner_radius);
        const int end = scene.w - inset;
        for (int column = inset; column < end; ++column) {
            const int ds_x = scene.x + column, ds_y = scene.y + row;
            // Behind the B pill (from DS column 223) is a regular, 64-pixel-wide repeat of the floor.
            canvas[(roster_scene_y + row) * width + roster_scene_x + column] =
                px(lower, ds_x >= 223 && ds_y < 20 ? ds_x - 192 : ds_x, ds_y);
        }
        if (hits) {
            // Painted floor replacing the native Back pill is decorative.
            const int touch_end = row < 20 ? std::min(end, 223 - scene.x) : end;
            const Rect area{scene.x + inset, scene.y + row, touch_end - inset, 1};
            if (row && hits->pieces.back().source.x == area.x && hits->pieces.back().source.w == area.w) {
                ++hits->pieces.back().source.h;
            } else {
                hits->map(area, roster_scene_x + inset, roster_scene_y + row);
            }
        }
    }
}

// What the unit wears, as the game's upper screen shows it: X may have taken off an item that is only tried on.
inline void draw_equipment_of_unit(Canvas& canvas, const DrawData& draw, const Tracker& tracker,
                                   const uint32_t* upper) {
    constexpr int slot_count = 5, name_x = 277;
    constexpr uint32_t light = 0xcbe3db, outline = 0x182038, blue = 0x3071db, dark_blue = 0x1859ba;
    draw_word(canvas, draw, 263, 34, draw.word(viewer_words::equipment));
    draw_rule(canvas, 263, 49, 104);
    for (int slot = 0; slot < slot_count; ++slot) {
        const int ds_y = 15 + 16 * slot, y = 51 + 16 * slot;
        if (!viewer_item_cards::has_pixel(upper, {155, ds_y, 90, 15}, [](uint32_t pixel) { return pixel == light; })) {
            continue;
        }
        const viewer_shop::Item& item = tracker.equipment[static_cast<size_t>(slot)];
        const int palette = item.ok ? viewer_shop::nearest_palette(upper, draw.assets->icons, item.id, 138, ds_y) : -1;
        if (palette >= 0) {
            viewer_shop::Canvas{canvas.data(), width, height}.item_icon(260, y, draw.assets->icons, item.id, palette);
        } else {
            viewer_shop_cards::ink(upper, canvas, {138, ds_y, 16, 16}, 260, y,
                                   [](uint32_t pixel) { return pixel != blue && pixel != dark_blue; });
        }
        for (int row = 0; row < 14; ++row) {
            for (int column = 0; column < 97; ++column) {
                const uint32_t pixel = px(upper, 154 + column, ds_y + row);
                if (pixel == light || pixel == outline) {
                    picture_limits::set_page_pixel(canvas, name_x + column, y + row,
                                                   pixel == light ? 0x492923 : 0xe8cc90);
                }
            }
        }
    }
}

inline const viewer_shop::PageSprite& sign_of(viewer_fitting_room::AbilityKind kind) {
    switch (kind) {
    case viewer_fitting_room::AbilityKind::reaction: return viewer_shop::sprite_tag_r;
    case viewer_fitting_room::AbilityKind::passive: return viewer_shop::sprite_tag_p;
    default: return viewer_shop::sprite_tag_a;
    }
}

constexpr int abilities_left_x = 175, abilities_right_x = 280;
constexpr int ability_name_dx = 17; // from its sign
constexpr size_t ability_rows_at_left = 2; // the two sets of actions

// The column of the reaction and the passive ability. Some French and Spanish names are so long that they would leave
// the page. Then the column moves to the left, as far as the set of actions in the same row has room for it.
inline int right_column_of_abilities(const DrawData& draw, const Tracker& tracker) {
    constexpr int names_end_x = 374, after_left_name = 2;
    const auto width_of = [&](size_t line) {
        return viewer_shop_cards::advance(draw, tracker.ability_name[line].data());
    };
    int room_ends = abilities_right_x, left_names_end = 0;
    for (size_t line = 0; line < tracker.abilities.count; ++line) {
        if (line < ability_rows_at_left) {
            const int name_end = abilities_left_x + ability_name_dx + width_of(line);
            left_names_end = std::max(left_names_end, name_end + after_left_name);
        } else {
            room_ends = std::min(room_ends, names_end_x - ability_name_dx - width_of(line));
        }
    }
    return std::min(abilities_right_x, std::max(room_ends, left_names_end));
}

// Where the sign of an ability line stands.
struct AbilityPlace {
    bool is_left;
    int y;
};
constexpr int beside_heading = 143, ability_row_1 = 159, ability_row_2 = 175;

// In the order of the DS: two sets of actions, the reaction and the passive ability.
constexpr std::array<AbilityPlace, 4> usual_ability_places{
    {{true, ability_row_1}, {true, ability_row_2}, {false, ability_row_1}, {false, ability_row_2}}};

// The Alchemist has a third set, "Items". It is a short word, so it stands under the first set, and the second one goes
// above the reaction. Then the right column can begin so far to the left that the longest French and Spanish names fit.
constexpr int right_x_with_items = 254;
constexpr std::array<AbilityPlace, 5> ability_places_with_items{{{true, ability_row_1},
                                                                 {false, beside_heading},
                                                                 {true, ability_row_2},
                                                                 {false, ability_row_1},
                                                                 {false, ability_row_2}}};

// The widest set takes 85 columns after its sign, the longest reaction 72 in English, 92 in Spanish and 97 in French.
inline void draw_abilities_of_unit(Canvas& canvas, const DrawData& draw, const Tracker& tracker) {
    constexpr int left_x = abilities_left_x, before_right_column = 6;
    const auto& abilities = tracker.abilities;
    const bool has_items = abilities.has_items_line();
    const int right_x = has_items ? right_x_with_items : right_column_of_abilities(draw, tracker);
    const int rule_end_x = has_items ? right_x - before_right_column : 368;
    draw_word(canvas, draw, left_x, 141, draw.word(viewer_words::abilities));
    draw_rule(canvas, left_x, 156, rule_end_x - left_x);
    for (size_t i = 0; i < abilities.count; ++i) {
        const AbilityPlace& place = has_items ? ability_places_with_items[i] : usual_ability_places[i];
        const int x = place.is_left ? left_x : right_x;
        page_sprite(canvas, draw.assets->page_art, sign_of(abilities.line[i].kind), x, place.y);
        draw_word(canvas, draw, x + ability_name_dx, place.y - 1, tracker.ability_name[i].data());
    }
}

inline void draw_roster_page(Canvas& canvas, Layout& hits, const DrawData& draw, const Tracker& tracker,
                             const uint32_t* lower, const uint32_t* upper) {
    draw_title_bar(canvas, draw, tracker, roster_top + 6);
    viewer_clan::card(canvas, roster_scene_x - 2, roster_scene_y - 2, roster_scene.w + 4, roster_scene.h + 4);
    draw_roster_picture(canvas, lower, &hits);
    draw_word(canvas, draw, 15, 173, hit_points(draw, tracker));
    draw_word(canvas, draw, 88, 173, magic_points(draw, tracker));
    // The mark of the best unit (MVP) or what the game shows in its place, without the panel behind it.
    viewer_shop_cards::ink(upper, canvas, {98, 176, 26, 8}, 139, 178,
                           [&](uint32_t pixel) { return pixel != px(upper, 94, 175); });
    draw_values(canvas, draw, tracker, 176, 34, 13, 253, false, upper);
    draw_equipment_of_unit(canvas, draw, tracker, upper);
    draw_abilities_of_unit(canvas, draw, tracker);
}

// While the room comes or goes the two DS screens have a light of their own. The unit's values follow the upper one.
inline void dim_roster_page(Canvas& canvas, const RosterLight& light) {
    constexpr int full_light = 16;
    constexpr Rect values{174, 34, width - 174, 158};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int light_here = values.contains(x, y) ? light.upper : light.lower;
            uint32_t& pixel = canvas[y * width + x];
            if (light_here < full_light) {
                pixel = native_fade(pixel, light_here);
            }
        }
    }
}

} // namespace viewer_fitting_cards
