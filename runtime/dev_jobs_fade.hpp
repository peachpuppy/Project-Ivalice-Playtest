#pragma once
// How one card of the Change Jobs page fades into the next: the list, the question and the job change. Called by
// dev_jobs_cards.hpp around the drawing of each picture.
#include "dev_jobs_drawing.hpp"

#include <vector>

namespace viewer_jobs_cards {

// The page's picture. When another card takes over, the panels of the two fade into each other over fade_frames
// pictures. The game's roster (floor, units, portrait) never fades where both pictures show it: it lies on the same
// pixels in all cards, and the game can be moving it, so a fading copy would trail behind the live one.
struct FadingPage {
    static constexpr int fade_frames = 8;
    static constexpr int half_fade = fade_frames / 2;
    enum class Card { none, list, without_list, question, accept };

    Canvas canvas;
    Card shown_card = Card::none; // the card drawn last
    int fade_pictures_left = 0;
    bool is_question_opening = false; // in this fade the question takes the place of the list
    // For each pixel: 0xff000000 and its colour where the roster shows, else 0. Set while the picture is drawn.
    std::vector<uint32_t> roster_marks;
    Canvas old_canvas; // the last picture of the card that goes
    std::vector<uint32_t> old_roster_marks;

    // The next picture does not fade from anything.
    void forget_card() {
        shown_card = Card::none;
        fade_pictures_left = 0;
    }

    // Call before drawing a picture, and dissolve() after it.
    void begin(Card card) {
        if (card != shown_card) {
            fade_pictures_left = 0;
            is_question_opening = shown_card == Card::list && card == Card::question;
            if (shown_card != Card::none && canvas.size() == static_cast<size_t>(width) * height) {
                fade_from(canvas);
            }
        }
        shown_card = card;
        roster_marks.assign(static_cast<size_t>(width) * height, 0u);
    }

    void fade_from(const Canvas& picture) {
        old_canvas = picture;
        old_roster_marks = roster_marks;
        fade_pictures_left = fade_frames;
    }

    static uint32_t blend(uint32_t from, uint32_t to, int steps_left, int steps) {
        const uint32_t from_weight = static_cast<uint32_t>(steps_left * 256 / steps);
        const auto channel = [&](int shift) {
            const uint32_t from_part = ((from >> shift) & 255u) * from_weight;
            const uint32_t to_part = ((to >> shift) & 255u) * (256u - from_weight);
            return ((from_part + to_part) >> 8) << shift;
        };
        return channel(16) | channel(8) | channel(0);
    }

    // The question puts Abilities where the job names were. The names go first and Abilities comes after them, so the
    // letters of the two never lie on each other. In between stands the colour halfway from one panel to the other.
    static constexpr uint32_t between_panels = 0x169cac;

    uint32_t names_then_abilities(size_t i) const {
        const uint32_t middle = roster_marks[i] ? canvas[i] : old_roster_marks[i] ? old_canvas[i] : between_panels;
        if (fade_pictures_left > half_fade) {
            return blend(old_canvas[i], middle, fade_pictures_left - half_fade, half_fade + 1);
        }
        return blend(middle, canvas[i], fade_pictures_left, half_fade + 1);
    }

    void dissolve() {
        drop_covered_marks();
        if (fade_pictures_left <= 0 || old_canvas.size() != canvas.size()) {
            return;
        }
        const bool has_marks = old_roster_marks.size() == canvas.size() && roster_marks.size() == canvas.size();
        for (size_t i = 0; i < canvas.size(); ++i) {
            if (has_marks && old_roster_marks[i] && roster_marks[i]) {
                continue; // the roster in both: the live one
            }
            const bool is_in_list = is_question_opening && has_marks &&
                                    list_area.contains(static_cast<int>(i % width), static_cast<int>(i / width));
            canvas[i] = is_in_list ? names_then_abilities(i)
                                   : blend(old_canvas[i], canvas[i], fade_pictures_left, fade_frames + 1);
        }
        --fade_pictures_left;
    }

    // A mark stays only where nothing was drawn over it afterwards.
    void drop_covered_marks() {
        for (size_t i = 0; i < roster_marks.size() && i < canvas.size(); ++i) {
            if (roster_marks[i] && (roster_marks[i] & 0xffffffu) != (canvas[i] & 0xffffffu)) {
                roster_marks[i] = 0;
            }
        }
    }

    // Another unit: the game takes its list away in one picture and slides the new one in. The page around it changes
    // at once, as the game's does; the old list and its two buttons fade.
    void fade_list_out(const Canvas& before, dev_game_language::Language language) {
        fade_from(canvas);
        for (const Rect& place : {list_area, help_button, back_place(language)}) {
            for (int y = place.y; y < place.y + place.h; ++y) {
                for (int x = place.x; x < place.x + place.w; ++x) {
                    const size_t i = static_cast<size_t>(y) * width + static_cast<size_t>(x);
                    old_canvas[i] = before[i];
                    old_roster_marks[i] = 0;
                }
            }
        }
    }
};

} // namespace viewer_jobs_cards
