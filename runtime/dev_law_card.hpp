#pragma once
// The Judge card: the game's own law header (DS upper screen rows 0 to 65) as one rounded card, trimmed to its content
// (the empty paper between the text and the Judge is left out). The window draws it at the battlefield's scale.
//
// Rows, colours and text places measured on the header (Galerria Deep): bar rows 0 to 15 and its dark edge 16 to 17;
// FORBIDDEN strip 18 to 23, its paper 24 to 39, rule 40 to 41; PRIVILEGE strip 42 to 47, paper 48 to 63, rule 64 to 65.
// Text in the game's font at the game's places (objective 32,0; law 40,24; privilege 40,48; no pixel off). Newly drawn:
// the rounded outline, the "!" tab, the FORBIDDEN / PRIVILEGE labels and the X / O marks. The Judge is the game's own.
#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "dev_judge_picture.hpp"
#include "dev_law_drawing.hpp"
#include "dev_law_state.hpp"
#include "dev_widescreen_assets.hpp"

namespace viewer_law {

// The rows' text ends this far from the card's right edge: the Judge's disc and the paper round it.
constexpr int card_right_part_width = (judge_radius + 3) + judge_radius + 2;
// The card is the DS header with its empty paper left out. The DS keeps every law on one row (the paper there is free
// from x 40 to the disc at x 214, the longest Spanish law ends at x 201), so for a long line less paper is left out:
// the card is `base` wide, or wider by what the line needs (161 px, the longest, needs 22). English laws all fit
// `base`; the objective in the bar above can be longer (the sky pirates' ends at x 236; the DS bar has room up to x
// 252).
constexpr int card_max_extra_width = 22;
constexpr int card_objective_x = 32;
constexpr int card_objective_margin = 4;
constexpr int card_max_objective_extra = 34;

inline int card_width(const State& state, const Assets& assets, int base_width) {
    if (!state.ok || !assets.font.ok()) {
        return base_width;
    }
    const int law_width = std::max(card_text_width(assets.font, state.law), card_text_width(assets.font, state.grant));
    const int objective_width =
        card_objective_x + card_text_width(assets.font, state.objective) + card_objective_margin;
    return std::max(
        std::clamp(card_text_x + law_width + card_right_part_width, base_width, base_width + card_max_extra_width),
        std::min(objective_width, base_width + card_max_objective_extra));
}

// The rows of the card, as on the DS header: the last part ends with the card.
struct CardRows {
    int end;
    uint32_t colour;
};

constexpr int bar_rows = 16;
constexpr int forbidden_strip_y = 18;
constexpr int privilege_strip_y = 42;
constexpr CardRows card_rows[] = {
    {bar_rows, bar_colour}, {forbidden_strip_y, bar_edge_colour}, {forbidden_strip_y + strip_rows, strip_colour},
    {40, paper_colour},     {privilege_strip_y, rule_colour},     {privilege_strip_y + strip_rows, strip_colour},
    {64, paper_colour}};

inline uint32_t card_row_colour(int y) {
    for (const CardRows& part : card_rows) {
        if (y < part.end) {
            return part.colour;
        }
    }
    return rule_colour;
}

// The Judge in a light disc at the right, over the rows, as the game's medallion.
inline void draw_judge(const Painter& painter, const JudgeArt& judge) {
    const int centre_x = painter.width - judge_radius - 3;
    constexpr int centre_y = 39;
    constexpr int inner_radius = judge_radius - 2;
    for (int y = centre_y - judge_radius; y <= centre_y + judge_radius; ++y) {
        for (int x = centre_x - judge_radius; x <= centre_x + judge_radius; ++x) {
            const int across = x - centre_x;
            const int down = y - centre_y;
            const int distance_squared = across * across + down * down;
            if (distance_squared <= judge_radius * judge_radius) {
                const bool is_ring = distance_squared >= inner_radius * inner_radius;
                put_inside_card(painter, x, y, is_ring ? medallion_ring_colour : medallion_colour);
            }
        }
    }
    if (!judge.ok()) {
        return;
    }
    for (int y = 0; y < JudgeArt::h; ++y) {
        for (int x = 0; x < JudgeArt::w; ++x) {
            const int colour = judge.at(x, y);
            if (colour) {
                painter.put(centre_x - JudgeArt::w / 2 + x, centre_y - JudgeArt::h / 2 + y,
                            judge.rgb[static_cast<size_t>(colour)]);
            }
        }
    }
}

// Objective, law and privilege: the game's font at the game's places. Without the font only the labels and marks.
inline void draw_card_texts(const Painter& painter, const State& state, const Font& font) {
    constexpr int mark_x = 22;
    const int text_right = painter.width - card_right_part_width;
    if (font.ok()) {
        card_text(painter, font, card_objective_x, 0, state.objective, ink_objective,
                  painter.width - card_objective_margin);
    }
    draw_row_label(painter, forbidden_strip_y, state.law_label, forbidden_label_colour, x_mark, mark_x);
    if (font.ok()) {
        card_text(painter, font, card_text_x, forbidden_strip_y + strip_rows, state.law, ink_law, text_right);
    }
    if (!state.grant[0]) {
        return;
    }
    draw_row_label(painter, privilege_strip_y, state.grant_label, privilege_label_colour, o_mark, mark_x);
    if (font.ok()) {
        card_text(painter, font, card_text_x, privilege_strip_y + strip_rows, state.grant, ink_privilege, text_right);
    }
}

inline void render_card(const State& state, const Assets& assets, uint32_t* pixels, int width, int height) {
    if (!pixels || width <= 0 || height <= 0) {
        return;
    }
    const Painter painter{pixels, width, height};
    draw_rows(painter, card_row_colour);
    draw_exclamation_tab(painter, bar_rows);
    draw_judge(painter, assets.judge);
    draw_card_edge(painter);
    draw_card_texts(painter, state, assets.font);
}

} // namespace viewer_law
