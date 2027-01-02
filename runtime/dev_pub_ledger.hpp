#pragma once
// The strip with "Quests Accepted" and the gil: two texts of the clan sheet, which the DS shows on its upper screen. It
// stands under the quest list, and beside the question whether to accept a quest.
#include <array>

#include "dev_pub_drawing.hpp"

namespace viewer_pub_cards {

inline bool is_clan_sheet(const uint32_t* upper) {
    if (!upper) {
        return false;
    }
    const auto pixel_at = [&](int x, int y) { return upper[y * 256 + x] & 0xffffff; };
    // The clan sheet's green ledger and gold money field must both be present.
    if (pixel_at(24, 120) != 0xc3d392 || pixel_at(99, 137) != 0xc3d392 || pixel_at(105, 156) != 0x71ba82 ||
        pixel_at(182, 156) != 0xd3c379) {
        return false;
    }
    int label_pixels = 0;
    int gil_pixels = 0;
    for (int y = 122; y < 137; ++y) {
        for (int x = 22; x < 99; ++x) {
            label_pixels += pixel_at(x, y) == 0x206949;
        }
    }
    for (int y = 157; y < 166; ++y) {
        for (int x = 235; x < 249; ++x) {
            gil_pixels += pixel_at(x, y) == 0x188259;
        }
    }
    return label_pixels >= 20 && gil_pixels >= 12;
}

// Store only the original two ink strips. A notice may replace the upper clan
// sheet. The last roster snapshot is usable only until that accept question ends.
struct Ledger {
    static constexpr int quests_columns = 122;
    // eight digits and the longest unit, the Spanish "guiles": columns 168 to 254
    static constexpr int gil_columns = 87;
    std::array<uint32_t, quests_columns * 16> quests{};
    std::array<uint32_t, gil_columns * 16> gil{};
    bool valid = false;

    void read(const uint32_t* upper) {
        valid = is_clan_sheet(upper);
        if (!valid) {
            return;
        }
        for (int y = 0; y < 16; ++y) {
            std::copy_n(upper + (121 + y) * 256 + 22, quests_columns, quests.data() + y * quests_columns);
            std::copy_n(upper + (154 + y) * 256 + 168, gil_columns, gil.data() + y * gil_columns);
        }
    }
};

constexpr int question_steps = 6; // the DS question box opens and closes in six pictures

// One of the two texts of the clan sheet, and which of its columns are copied to where.
struct LedgerText {
    const uint32_t* pixels;
    int columns;
    bool is_money;
};

inline void copy_ledger_text(const LedgerText& text, int first_column, int end_column, Canvas& canvas, int x, int y) {
    constexpr uint32_t bright_ink = 0xffe6a5;
    constexpr uint32_t dark_ink = 0xcba368;
    for (int row = 0; row < 16; ++row) {
        for (int column = first_column; column < end_column; ++column) {
            const uint32_t pixel = text.pixels[row * text.columns + column] & 0xffffffu;
            const bool is_digit = pixel == (text.is_money ? 0x491810u : 0x002849u);
            const bool is_word = pixel == (text.is_money ? 0x188259u : 0x206949u);
            const bool is_edge = !text.is_money && pixel == 0x209279;
            if (is_digit || is_word || is_edge) {
                picture_limits::set_page_pixel(canvas, x + column, y + row, is_edge ? dark_ink : bright_ink);
            }
        }
    }
}

// `open_steps` of question_steps: like the question box it grows from its middle and has its words when it is whole.
inline void draw_ledger(const Ledger& ledger, Canvas& canvas, bool on_notice, int down_by = 0,
                        int open_steps = question_steps) {
    if (!ledger.valid || open_steps <= 0) {
        return;
    }
    // The right margin of the notice is clear between its native text (ends at
    // x235) and scroll rail (starts at x364). Keep Yes/No and the footer free.
    // Under the list the strip stands between the Sort button (up to column 125 in French) and Back (from 352).
    const Rect whole = on_notice ? Rect{237, 87 + down_by, 126, 39} : Rect{133, 196 + down_by, 212, 18};
    const int box_width = whole.w * open_steps / question_steps;
    const int box_height = whole.h * open_steps / question_steps;
    const int x = whole.x + (whole.w - box_width) / 2;
    const int y = whole.y + (whole.h - box_height) / 2;
    fill_rounded_rect(canvas, x, y, box_width, box_height, 4, 0x321e19);
    fill_rounded_rect(canvas, x + 1, y + 1, box_width - 2, box_height - 2, 3, 0x976140);
    fill_rounded_rect(canvas, x + 2, y + 2, box_width - 4, box_height - 4, 2, 0x683727);
    if (open_steps < question_steps) {
        return;
    }
    constexpr int label_columns = 88; // the label ends at column 81 at most, 15/15 begins at 93
    const LedgerText quests{ledger.quests.data(), Ledger::quests_columns, false};
    const LedgerText gil{ledger.gil.data(), Ledger::gil_columns, true};
    copy_ledger_text(quests, 0, label_columns, canvas, x + 2, y + 1);
    copy_ledger_text(quests, label_columns, quests.columns, canvas, on_notice ? x + 2 : x - 4, y + 1);
    if (on_notice) {
        fill_rect(canvas, x + 4, y + 19, box_width - 8, 1, 0xb3774f);
        copy_ledger_text(gil, 0, gil.columns, canvas, x + 36, y + 20);
    } else {
        fill_rect(canvas, x + 120, y + 3, 1, 12, 0xb3774f);
        copy_ledger_text(gil, 0, gil.columns, canvas, x + 122, y + 1);
    }
}

} // namespace viewer_pub_cards
