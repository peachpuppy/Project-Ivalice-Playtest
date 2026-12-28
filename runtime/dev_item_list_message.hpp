#pragma once
// A message box of the game over one of our pages: a hint, a help text, or the question whether to sort the items.
// Called by dev_item_cards.hpp and dev_fitting_cards.hpp.
#include "dev_item_list_painter.hpp"

namespace viewer_item_cards {

// The game's signs and soft outlines stay as they are, on our paper instead of its square blue box.
inline int message_colour(uint32_t pixel) {
    constexpr int nothing = -1;
    switch (pixel) {
    case message_ground:
    case 0x75dfd7: return nothing; // the frame
    case dark_outline: return 0xd8ba80;
    case light_letter: return Painter::brown;
    case 0xff4d0c: return 0x9e3e19;
    default: return static_cast<int>(pixel);
    }
}

// The outline and the inside of an answer. On the DS the letters of the chosen one have other colours.
inline int answer_colour(uint32_t pixel, bool is_chosen) {
    if (pixel == dark_outline || pixel == 0xff4d0c) {
        return is_chosen ? 0x9e3e19 : 0xd8ba80;
    }
    if (pixel == light_letter || pixel == 0xffcf6d) {
        return is_chosen ? 0xffcf6d : static_cast<int>(Painter::brown);
    }
    return message_colour(pixel);
}

inline void Painter::dim_page(int size) {
    for (uint32_t& pixel : canvas) {
        const uint32_t dimmed = ((pixel & 0xfefefe) >> 1) + ((pixel & 0xfcfcfc) >> 2);
        pixel = viewer_prompt::toward(pixel & 0xffffffu, dimmed, size);
    }
}

// size: how far the game has opened the box (dev_prompt_motion.hpp). Until it is full and has its words (`is_empty`),
// only the bare card and its share of the dimming are drawn: memory runs a picture ahead of the screen, which still
// shows the page around the smaller box. is_page_dimmed: the game darkens the page behind most of its messages, but not
// behind those over the rows of a list.
inline void Painter::draw_message(Screen lower, Rect box, Page page, int cursor, int size, bool is_empty,
                                  bool is_page_dimmed) {
    constexpr int question_width = 300, smallest_width = 16, smallest_height = 5;
    Rect card{0, 0, page == Page::sort ? question_width : box.w + 18, box.h + 16};
    // The box spans the screen centre, which is one column wider than in the old 16:9 picture. With width + 1 the left
    // edge and the words left of the centre keep their places.
    card.x = (width + 1 - card.w) / 2;
    card.y = (viewer_clan::height - card.h) / 2;
    if (is_page_dimmed) {
        dim_page(size);
    }
    hits.pieces.clear();
    if (is_empty || size < viewer_prompt::full) {
        const Rect opening = viewer_prompt::grown(card, size);
        if (opening.w >= smallest_width && opening.h >= smallest_height) {
            viewer_clan::card(canvas, opening.x, opening.y, opening.w, opening.h);
        }
        return;
    }
    viewer_clan::card(canvas, card.x, card.y, card.w, card.h);
    if (page == Page::sort) {
        draw_question(lower, box, card, cursor);
        return;
    }
    const Rect words{box.x + 2, box.y + 1, box.w - 4, box.h - 2};
    copy_colours(lower, words, card.x + 11, card.y + 9, message_colour);
    map_touch(words, card.x + 9, card.y + 8, box.w, box.h);
}

// The question over a line, and the two answers beside each other under it. On the DS they stand one under the other.
inline void Painter::draw_question(Screen lower, Rect box, Rect card, int cursor) {
    constexpr int answer_height = 16, answer_width = 90;
    const int ds_x = box.x + 2;
    const int answers_y = box.y + box.h - 34;
    // A question of more than two lines pushes the answers down.
    const int extra_height = std::max(0, (box.h - 60) / answer_height) * answer_height;
    const int question_y = box.y + 1;
    copy_colours(lower, {ds_x, question_y, box.w - 4, answers_y - question_y}, card.x + 13, card.y + 7, message_colour);
    draw_rule(card.x + 12, card.y + 45 + extra_height, card.w - 24);
    int row_of_pointer = -1;
    for (int row = 0; row < 2; ++row) {
        if (has_pixel(lower, {ds_x, answers_y + row * answer_height, pointer_width, answer_height}, is_pointer)) {
            row_of_pointer = row;
        }
    }
    for (int row = 0; row < 2; ++row) {
        const Rect answer{ds_x, answers_y + row * answer_height, answer_width, answer_height};
        const int x = card.x + 45 + row * 142, y = card.y + 55 + extra_height;
        if (cursor < 0) {
            copy_colours(lower, answer, x, y, message_colour);
        } else {
            // The screen may still have the pointer on the other answer. Both of its pictures, with and without the
            // pointer, are there and go to the answer that the game's memory has chosen.
            const int pointer_row = row_of_pointer < 0 ? row : (row == cursor ? row_of_pointer : 1 - row_of_pointer);
            draw_answer(lower, answer, answers_y + pointer_row * answer_height, x, y, row == cursor);
        }
        map_touch(answer, x - 12, y - 4, 109, 22);
    }
}

inline void Painter::draw_answer(Screen lower, Rect answer, int pointer_y, int x, int y, bool is_chosen) {
    copy_colours(lower, {answer.x, pointer_y, pointer_width, answer.h}, x, y, message_colour);
    copy_colours(lower, {answer.x + pointer_width, answer.y, answer.w - pointer_width, answer.h}, x + pointer_width, y,
                 [is_chosen](uint32_t pixel) { return answer_colour(pixel, is_chosen); });
}

} // namespace viewer_item_cards
