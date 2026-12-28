#pragma once
// The parts of the battle's Unit Info panel, drawn on a narrow page: the header, the values, EQUIPMENT and ABILITIES.
// dev_battle_unit_panel.hpp puts them side by side.
#include "dev_unit_tracker.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace viewer_fitting_room {

template <size_t size>
void number(char (&out)[size], int value) {
    static_assert(size >= 12, "room for any int, its sign and the end");
    std::snprintf(out, size, "%d", value);
}

inline const char* name_or(const char* name, const char* fallback) { return name && name[0] ? name : fallback; }

// The colours of the game's own page about a unit.
constexpr uint32_t c_unit_number = 0x28b2e3, c_exp_label = 0xbaa238, c_hp_label = 0x49aaaa, c_mp_label = 0xeba292,
                   c_meter_edge = 0x002838, c_meter_empty = 0x003051, c_hp_fill = 0x28d3e3, c_mp_fill = 0xeba292,
                   c_exp_from = 0xf3ba20, c_exp_to = 0xe35920;

inline uint32_t blend(uint32_t from, uint32_t to, int step, int steps) {
    if (steps <= 0) {
        return from;
    }
    uint32_t mixed = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int channel_from = static_cast<int>((from >> shift) & 255u),
                  channel_to = static_cast<int>((to >> shift) & 255u);
        mixed |= static_cast<uint32_t>(channel_from + (channel_to - channel_from) * step / steps) << shift;
    }
    return mixed;
}

// What is painted after the page has got its colours, because it has its own: the items' icons and the game's pieces.
struct IconDraws {
    bool words = true; // false: the page without its texts (dev_battle_unit_info.hpp writes them)
    std::array<std::array<int, 4>, equipment_slots> d{};
    int n = 0;

    void add(int x, int y, int id, int pal) {
        if (n < static_cast<int>(d.size())) {
            d[static_cast<size_t>(n++)] = {x, y, id, pal};
        }
    }

    struct Sprite {
        int x = 0, y = 0;
        viewer_shop::PageSprite s{0, 0, 0, 0};
    };

    std::array<Sprite, 24> sprites{};
    int sprite_n = 0;

    void sprite(int x, int y, const viewer_shop::PageSprite& s) {
        if (sprite_n < static_cast<int>(sprites.size())) {
            sprites[static_cast<size_t>(sprite_n++)] = {x, y, s};
        }
    }
};

// The page from top to bottom: the portrait with number, name and job; level, HP and MP with their bars; the eight
// values beside EQUIPMENT; ABILITIES. The headings, the tags, the empty slot and the portrait come from the player's
// own game (PageArt); without that file the page has simple ones in the same places.
constexpr viewer_shop::Stat page_stats[8] = {viewer_shop::move,   viewer_shop::jump,      viewer_shop::evasion,
                                             viewer_shop::speed,  viewer_shop::attack,    viewer_shop::defense,
                                             viewer_shop::magick, viewer_shop::resistance};
constexpr int page_row = 13, page_item_row = 17, page_tag_row = 16, page_top_h = 36, page_header_h = 11;
constexpr int page_columns_y = 4 + page_top_h + 3 * page_row + 4; // stats | EQUIPMENT
constexpr int page_columns_h = std::max(8 * page_row, page_header_h + 5 * page_item_row);
constexpr int page_abilities_y = page_columns_y + page_columns_h + 4;           // ABILITIES
constexpr int page_h = page_abilities_y + page_header_h + 4 * page_tag_row + 4; // the page's last row
// In place of the game's picture of an empty slot.
constexpr const char* empty_slot[15] = {".....#####.....", "...#########...", "..###########..", ".#############.",
                                        ".#############.", "###############", "###############", "###############",
                                        "###############", "###############", ".#############.", ".#############.",
                                        "..###########..", "...#########...", ".....#####....."};
constexpr uint32_t c_portrait_ring = 0x002849, c_portrait_face = 0x0069aa;
constexpr uint32_t c_page_value = 0x61fbfb; // the page's stat numbers

// Draws one block of the page after the other. Icons and the game's own pieces are only noted in `draws`: they are
// painted after the page has got its colours (unit_page).
class BlockPainter {
public:
    BlockPainter(const Tracker& unit_tracker, const viewer_shop::Canvas& page, const viewer_shop::ItemIcons* item_icons,
                 const viewer_shop::IconMemory* icon_memory, IconDraws& icon_draws, const viewer_shop::PageArt* art)
        : tracker(unit_tracker),
          unit(unit_tracker.unit),
          canvas(page),
          icons(item_icons),
          memory(icon_memory),
          draws(icon_draws),
          has_game_art(art && art->ok()),
          right(page.pw - 5),
          middle(page.pw / 2) {}

    void draw() {
        draw_portrait();
        draw_names();
        draw_meters();
        draw_values();
        draw_equipment();
        draw_abilities();
    }

private:
    using PageSprite = viewer_shop::PageSprite;

    static constexpr int left = 5, top = 4;

    const Tracker& tracker;
    const Unit& unit;
    const viewer_shop::Canvas& canvas;
    const viewer_shop::ItemIcons* icons;
    const viewer_shop::IconMemory* memory;
    IconDraws& draws;
    const bool has_game_art;
    const int right, middle;

    void write(int x, int y, const char* text, uint32_t colour, int end_x) {
        if (draws.words) {
            canvas.text(x, y, text, colour, end_x);
        }
    }

    // With its last letter before end_x.
    void write_number(int end_x, int y, const char* text, uint32_t colour, int limit_x) {
        write(end_x - viewer_shop::text_w(text), y, text, colour, limit_x);
    }

    void draw_header(int x, int y, const PageSprite& first_half, const PageSprite& second_half, const char* word) {
        canvas.box(x - 2, y + page_header_h - 2, right - x + 4, 1, viewer_shop::c_line);
        if (has_game_art) {
            draws.sprite(x, y, first_half);
            draws.sprite(x + first_half.w, y, second_half);
        } else {
            canvas.text(x, y, word, viewer_shop::c_bar_text, right);
        }
    }

    // The round picture with the head of the unit's race.
    void draw_portrait() {
        constexpr int radius = 17, inner_radius = 15, centre = top + radius;
        for (int y = -radius; y <= radius; ++y) {
            for (int x = -radius; x <= radius; ++x) {
                const int distance = x * x + y * y;
                if (distance <= radius * radius) {
                    const bool is_ring = distance >= inner_radius * inner_radius;
                    canvas.put(centre + x, centre + y, is_ring ? c_portrait_ring : c_portrait_face);
                }
            }
        }
        if (has_game_art) {
            // The head stands in columns 3 to 21 and rows 4 to 29 of its picture: the head is centred, not the picture.
            draws.sprite(centre - 12, centre - 16, viewer_shop::race_silhouette(unit.race));
        }
    }

    void draw_names() {
        constexpr int names_x = top + 36;
        int x = names_x;
        if (unit.unit_number > 0 || !unit.roster || unit.is_recruit) {
            char text[12];
            std::snprintf(text, sizeof text, "%02d", unit.unit_number);
            write(x, 8, text, c_unit_number, right);
            x += viewer_shop::text_w(text) + 3;
        }
        write(x, 8, name_or(tracker.name, "?"), viewer_shop::c_bright, right);
        write(names_x + 2, 22, name_or(tracker.job_name, "?"), viewer_shop::c_dim, right);
    }

    // The level and the experience, HP and MP, each with its bar up to the right edge.
    void draw_meters() {
        using viewer_shop::c_bright;
        using viewer_shop::text_w;
        const int level_end = left + text_w("Lv. 99");
        int y = top + page_top_h;
        char text[12];
        write(left, y, "Lv.", c_exp_label, right);
        number(text, unit.level);
        write_number(level_end, y, text, c_bright, right);
        const int exp_x = level_end + 6, exp_value_x = exp_x + text_w("EXP.") + 2;
        const int exp_value_end = exp_value_x + text_w("99");
        write(exp_x, y, "EXP.", c_exp_label, right);
        number(text, unit.exp);
        write(exp_value_x, y, text, c_bright, exp_value_end + 1);
        draw_bar(exp_value_end + 3, y, unit.exp, 100, c_exp_from, c_exp_to);
        draw_points(y + page_row, "HP", c_hp_label, unit.hp, unit.max_hp, c_hp_fill);
        draw_points(y + 2 * page_row, "MP", c_mp_label, unit.mp, unit.max_mp, c_mp_fill);
    }

    void draw_points(int y, const char* word, uint32_t word_colour, int value, int max, uint32_t bar_colour) {
        const int value_end = left + viewer_shop::text_w("EXP.") + 3 + viewer_shop::text_w("999/999");
        char text[24];
        std::snprintf(text, sizeof text, "%d/%d", value, max);
        write(left, y, word, word_colour, right);
        write_number(value_end, y, text, viewer_shop::c_bright, value_end + 1);
        draw_bar(value_end + 4, y, value, max, bar_colour, bar_colour);
    }

    void draw_bar(int x, int y, int value, int max, uint32_t first_colour, uint32_t last_colour) {
        const int bar_width = right - x;
        if (bar_width < 8) {
            return;
        }
        canvas.box(x, y + 1, bar_width, 6, c_meter_edge);
        canvas.box(x + 1, y + 2, bar_width - 2, 4, c_meter_empty);
        const int inner_width = bar_width - 2;
        const int filled = max > 0 ? std::clamp(inner_width * value / max, 0, inner_width) : 0;
        for (int i = 0; i < filled; ++i) {
            canvas.box(x + 1 + i, y + 2, 1, 4, blend(first_colour, last_colour, i, inner_width - 1));
        }
    }

    // The numbers stand where the game's page has them, or farther right when the longest word needs it.
    void draw_values() {
        using viewer_shop::text_w;
        int value_end = middle - 4 - text_w("+99") - 1;
        for (viewer_shop::Stat stat : page_stats) {
            value_end = std::max(value_end, left + 2 + text_w(viewer_shop::stat_label[stat]) + text_w("999"));
        }
        int y = page_columns_y;
        for (viewer_shop::Stat stat : page_stats) {
            char text[12];
            number(text, tracker.value(stat));
            if (tracker.value(stat) < 0) {
                text[0] = 0; // not known: for a few pictures while the game draws the page of the next unit
            }
            write(left + 2, y, viewer_shop::stat_label[stat], viewer_shop::c_text, value_end - text_w(text) - 1);
            write_number(value_end + 1, y, text, c_page_value, value_end + 2);
            y += page_row;
        }
    }

    void draw_equipment() {
        const int x = middle + 4;
        draw_header(x, page_columns_y, viewer_shop::sprite_equipment_1, viewer_shop::sprite_equipment_2, "EQUIPMENT");
        int y = page_columns_y + page_header_h;
        for (const Item& item : tracker.equipment) {
            if (!item.ok) {
                draw_empty_slot(x, y + 1);
            } else {
                if (icons && icons->ok()) {
                    draws.add(x, y + 1, item.id, memory ? memory->get(item.id) : 0);
                }
                write(x + 18, y + 5, name_or(item.name, "?"), viewer_shop::c_text, right);
            }
            y += page_item_row;
        }
    }

    void draw_empty_slot(int x, int y) {
        if (has_game_art) {
            draws.sprite(x, y, viewer_shop::sprite_empty_slot);
            return;
        }
        for (int row = 0; row < 15; ++row) {
            for (int column = 0; column < 15; ++column) {
                if (empty_slot[row][column] == '#') {
                    canvas.put(x + column, y + row, viewer_shop::c_bar);
                }
            }
        }
    }

    // The two sets of A-Abilities, the R-Ability and the P-Ability, each with its tag.
    void draw_abilities() {
        struct Tag {
            const PageSprite& sprite;
            int kind;
        };

        static constexpr Tag tags[4] = {{viewer_shop::sprite_tag_a, viewer_shop::a_ability},
                                        {viewer_shop::sprite_tag_a, viewer_shop::a_ability},
                                        {viewer_shop::sprite_tag_r, viewer_shop::r_ability},
                                        {viewer_shop::sprite_tag_p, viewer_shop::p_ability}};
        draw_header(left, page_abilities_y, viewer_shop::sprite_abilities_1, viewer_shop::sprite_abilities_2,
                    "ABILITIES");
        int y = page_abilities_y + page_header_h;
        for (int i = 0; i < 4; ++i) {
            if (has_game_art) {
                draws.sprite(left, y, tags[i].sprite);
            } else {
                canvas.tag(left + 3, y + 4, tags[i].kind);
            }
            write(left + 19, y + 4, tracker.ability_line[i].data(), viewer_shop::c_bright, right);
            y += page_tag_row;
        }
    }
};

inline void draw_info_page(const Tracker& tracker, const viewer_shop::Canvas& canvas,
                           const viewer_shop::ItemIcons* icons, const viewer_shop::IconMemory* memory, IconDraws& draws,
                           const viewer_shop::PageArt* art) {
    BlockPainter(tracker, canvas, icons, memory, draws, art).draw();
}

// page_width wide and page_h high, on plain blue.
inline std::vector<uint32_t> unit_page(const Tracker& tracker, int page_width, const viewer_shop::ItemIcons* icons,
                                       const viewer_shop::IconMemory* memory, const viewer_shop::PageArt* art,
                                       bool words) {
    std::vector<uint32_t> page(static_cast<size_t>(page_width) * page_h, viewer_shop::c_fill);
    const viewer_shop::Canvas canvas{page.data(), page_width, page_h};
    IconDraws draws;
    draws.words = words;
    if (tracker.unit.ok) {
        draw_info_page(tracker, canvas, icons, memory, draws, art);
    }
    for (uint32_t& pixel : page) {
        pixel = viewer_shop::unit_info_colour(pixel);
    }
    if (icons && icons->ok()) {
        for (int i = 0; i < draws.n; ++i) {
            const auto& draw = draws.d[i];
            canvas.item_icon(draw[0], draw[1], *icons, draw[2], draw[3]);
        }
    }
    if (art && art->ok()) {
        for (int i = 0; i < draws.sprite_n; ++i) {
            const auto& draw = draws.sprites[i];
            canvas.sprite(draw.x, draw.y, *art, draw.s);
        }
    }
    return page;
}

} // namespace viewer_fitting_room
