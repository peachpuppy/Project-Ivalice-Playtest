#pragma once
// Our Save and Load page.
//
// Save and Load are vertical on the DS. Keep the game's save system and menu
// state authoritative: the horizontal cards only rearrange its live pixels.
// What the page is doing is read from game memory (dev_slot_pages.hpp). Colours are only used to copy its art.
//
//   dev_slot_page_state.hpp     what the page shows, updated once for each picture
//   dev_slot_card.hpp           a slot card; dev_slot_sign.hpp: the gold sign of a finished game on it
//   dev_slot_rail.hpp           instructions, messages and questions below the cards
//   dev_slot_back_button.hpp    the B button
//   dev_slot_page_ink.hpp       copies text without its ground
#include <cstddef>
#include <cstdint>

#include "dev_slot_back_button.hpp"
#include "dev_slot_card.hpp"
#include "dev_slot_page_state.hpp"
#include "dev_slot_rail.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_slots {

inline void draw_page_ground(const State& state, const PageColours& colours, const uint32_t* parchment,
                             const DrawData& data, Canvas& canvas) {
    using namespace viewer_clan;
    system_paper(parchment, canvas, data.language());
    rounded(canvas, 7, 19, 370, 178, 7, 0x795637);
    card(canvas, 7, 17, 370, 178);
    rounded(canvas, 11, 21, 362, 24, 5, colours.heading);
    band(canvas, 16, 43, 352, 1, colours.heading_line);
    label(canvas, data, 21, 24, data.word(state.page == Page::load ? viewer_words::load : viewer_words::save), 0x402823,
          0x85432e, 0xffe5ba);
}

// The page darkens like the DS one; the message stands bright in the rail, as its box does there. The B button is
// darkened too, from the last picture that had it.
inline void darken_behind_message(const State& state, const PageColours& colours, const uint32_t* lower,
                                  const uint32_t* wide, int stride, Canvas& canvas, Layout& hits) {
    for (auto& colour : canvas) {
        colour = dim(colour);
    }
    if (state.dialog.w) {
        draw_rail(canvas, colours);
        draw_message(state, colours, lower, wide, stride, canvas, hits);
    }
    if (state.corner.empty()) {
        return;
    }
    const Canvas before = canvas;
    Layout no_hits;
    draw_back_button(state.corner.data(), 256, canvas, no_hits);
    for (size_t i = 0; i < canvas.size(); ++i) {
        if (canvas[i] != before[i]) {
            canvas[i] = dim(canvas[i]);
        }
    }
}

inline void compose(const State& state, const uint32_t*, const uint32_t* lower, Canvas& canvas,
                    const uint32_t* parchment, const DrawData& data, Layout& hits, const uint32_t* wide = nullptr,
                    int stride = 0) {
    constexpr int slot_x[2] = {15, 195};
    const PageColours colours = colours_of(state.page);
    hits.pieces.clear();
    draw_page_ground(state, colours, parchment, data, canvas);
    for (int slot = 0; slot < 2; ++slot) {
        draw_slot(state, canvas, slot, slot_x[slot]);
    }
    viewer_clan::rounded(canvas, rail_x, 141, rail_width, 30, 4, colours.rail_edge);
    draw_rail(canvas, colours);

    const TallQuestion tall = state.stage == Stage::confirm ? find_tall_question(lower, state.dialog) : TallQuestion{};
    if (state.dimmed) {
        // Behind a message the page stays as it was: its strip is dark now, so read the kept one.
        draw_instructions(state.cards.data(), canvas);
    } else if (state.stage == Stage::pick) {
        draw_instructions(lower, canvas);
        for (int slot = 0; slot < 2; ++slot) {
            map_card_touches(hits, slot, slot_x[slot]);
        }
    } else if (tall.lines) {
        draw_tall_question(lower, state.dialog, tall, colours, canvas, hits);
    } else if (state.stage == Stage::confirm) {
        draw_question(state, colours, lower, canvas, hits);
    } else {
        draw_message(state, colours, lower, wide, stride, canvas, hits);
    }

    const bool has_tall_rail = state.wide_message || tall.lines;
    if (!has_tall_rail || state.dimmed) {
        viewer_clan::band(canvas, rail_x + 2, 172, rail_width - 4, 1, 0xc39f66);
    }
    if (state.dimmed) {
        darken_behind_message(state, colours, lower, wide, stride, canvas, hits);
    } else {
        draw_back_button(wide, stride, canvas, hits);
    }
}

} // namespace viewer_system_slots
