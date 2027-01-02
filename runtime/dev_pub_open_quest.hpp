#pragma once
// An open quest (A in the quest list). The panel of the list goes across the whole width. The game's tab and title
// stand at the left, RANK, FEE and DAYS and the scroll bar at the right, the text and the Accept question at their DS
// places. The Clan Menu draws its quests and articles with draw_notice() too (dev_clan_quest_text.hpp).
#include "dev_pub_drawing.hpp"
#include "dev_pub_footers.hpp"
#include "dev_quest_page_content.hpp"
#include "dev_scroll_bar.hpp"

namespace viewer_pub_cards {

inline void draw_panel(Canvas& canvas, int x, int y, int w, int h) {
    fill_rounded_rect(canvas, x, y, w, h, 3, 0x040408);
    fill_rounded_rect(canvas, x + 1, y + 1, w - 2, h - 2, 2, outer_rim_colour);
    fill_rounded_rect(canvas, x + 2, y + 2, w - 4, h - 4, 2, inner_rim_colour);
    fill_rect(canvas, x + 3, y + 3, w - 6, h - 6, panel_colour);
    fill_rect(canvas, x + 3, y + 3, w - 6, 12, heading_band_colour);
    fill_rect(canvas, x + 2, y + h - 3, w - 4, 1, 0xbe823c);
}

constexpr int notice_body_y = 32;
constexpr int notice_shift = 4;
constexpr int notice_bottom = 198;

inline bool is_heading_pixel(uint32_t pixel) {
    return pixel == heading_band_colour || pixel == heading_colour || pixel == 0x963c2c;
}

inline bool is_near_black(uint32_t pixel) {
    return pixel != outside && (pixel >> 16) <= 0x10 && ((pixel >> 8) & 255) <= 0x10 && (pixel & 255) <= 0x14;
}

inline int count_heading_pixels(const DsPicture& ds, int first_x, int end_x, int first_y, int end_y) {
    int count = 0;
    for (int y = first_y; y < end_y; ++y) {
        for (int x = first_x; x < end_x; ++x) {
            count += ds.at(x, y) == heading_colour;
        }
    }
    return count;
}

inline bool is_notice_page(const DsPicture& ds) {
    if (!ds.pixels) {
        return false;
    }
    // Columns that never move: the header's right half (outline, heading band) and the black
    // line between the header and the body.
    for (const int x : {150, 170, 200, 230, 245}) {
        if (!is_near_black(ds.at(x, 31))) {
            return false;
        }
        const uint32_t outline = ds.at(x, 2);
        if (outline != 0x040408 && outline != 0x04040c) {
            return false;
        }
        for (int y = 8; y <= 11; ++y) {
            if (!is_heading_pixel(ds.at(x, y))) {
                return false;
            }
        }
    }
    return count_heading_pixels(ds, 140, 252, 7, 13) > 30;
}

// The coloured tab over the title: "Available", "Accepted", "Completed". It always has the same place, size and shape,
// whatever its colour, word and language. A quest completed before has a round medal over the tab's left end, which
// reaches two rows below it.
constexpr uint32_t tab_outline = 0x1c0c00;
constexpr uint32_t medal_outline = 0x3c140c;

struct TabRow {
    int first;
    int first_with_medal;
    int last;
};

constexpr TabRow tab_shape[] = {{5, 3, 86}, {3, 2, 87}, {2, 1, 87}, {1, 0, 86}, {1, 0, 86},
                                {0, 0, 85}, {0, 0, 85}, {0, 0, 84}, {0, 0, 84}, {0, 0, 83},
                                {0, 0, 83}, {1, 0, 82}, {1, 0, 82}, {2, 0, 81}, {3, 1, 81}};
constexpr TabRow medal_shape_below[] = {{0, 2, 14}, {0, 3, 13}};

inline void draw_tab(const DsPicture& ds, Canvas& canvas, Offset header) {
    const auto copy_row = [&](int y, int first, int last) {
        const Rect row{first + header.dx, y + header.dy, last - first + 1, 1};
        copy_pixels(ds, canvas, row, first + header.card_dx(), y + header.card_dy(), [](uint32_t) { return true; });
    };
    int y = 0;
    for (const TabRow& row : tab_shape) {
        // The medal covers the tab's own outline.
        const bool has_medal = ds.at(row.first + header.dx, y + header.dy) != tab_outline;
        copy_row(y, has_medal ? row.first_with_medal : row.first, row.last);
        ++y;
    }
    for (const TabRow& row : medal_shape_below) {
        if (ds.at(row.first_with_medal + header.dx, y + header.dy) == medal_outline) {
            copy_row(y, row.first_with_medal, row.last);
        }
        ++y;
    }
}

constexpr int title_y = 15;
constexpr int title_rows = 15;

inline bool is_heading_letter(uint32_t pixel) {
    return pixel == heading_colour || pixel == 0x963c2c;
}

// The Clan Primer opens its articles on the same page (dev_clan_quest_text.hpp). An article has a heading over its
// title instead of the tab and of RANK, FEE and DAYS, and a notice has a small sign before its title.
enum class NoticeHeader { quest, article };

inline void draw_article_header(const DsPicture& ds, Canvas& canvas, Offset header) {
    constexpr Rect heading{8, 4, 200, 10};
    constexpr Rect title{4, title_y, 244, title_rows};
    constexpr Rect sign{17, title_y, 14, title_rows};
    const auto on_ds = [&](const Rect& place) {
        return Rect{place.x + header.dx, place.y + header.dy, place.w, place.h};
    };
    copy_pixels(ds, canvas, on_ds(heading), heading.x + header.card_dx(), heading.y + header.card_dy(),
                is_heading_letter);
    copy_pixels(ds, canvas, on_ds(title), title.x + header.card_dx(), title.y + header.card_dy(), is_letter);

    // The sign has some of the ground's colours inside, so its rows are copied whole too.
    const auto is_sign = [](uint32_t pixel) {
        return pixel != outside && !is_letter(pixel) && !viewer_clan::ledger_ground(pixel);
    };
    for (int y = sign.y; y < sign.y + sign.h; ++y) {
        int first = sign.w;
        int last = -1;
        for (int x = 0; x < sign.w; ++x) {
            if (!is_sign(ds.at(sign.x + x + header.dx, y + header.dy))) {
                continue;
            }
            first = std::min(first, x);
            last = x;
        }
        if (last < first) {
            continue;
        }
        const Rect row{sign.x + first + header.dx, y + header.dy, last - first + 1, 1};
        copy_pixels(ds, canvas, row, sign.x + first + header.card_dx(), y + header.card_dy(),
                    [](uint32_t) { return true; });
    }
}

inline void draw_notice_header(const DsPicture& ds, Canvas& canvas, Offset header, NoticeHeader kind) {
    const int dx = header.card_dx();
    const int dy = header.card_dy();
    // The DS header across the width (outline, rims, heading band, title row). Settled, it starts
    // at the top row so no part of the game's own tab can show above it.
    fill_rounded_rect(canvas, 1 + dx, dy, width - 2, 32, 3, 0x040408);
    fill_rounded_rect(canvas, 2 + dx, 1 + dy, width - 4, 30, 2, outer_rim_colour);
    fill_rounded_rect(canvas, 3 + dx, 2 + dy, width - 6, 28, 2, inner_rim_colour);
    fill_rect(canvas, 4 + dx, 3 + dy, width - 8, 2, 0xae5938);
    fill_rect(canvas, 4 + dx, 5 + dy, width - 8, 2, 0xaa5138);
    fill_rect(canvas, 4 + dx, 7 + dy, width - 8, 6, heading_band_colour);
    fill_rect(canvas, 4 + dx, 13 + dy, width - 8, 15, 0xa24938);
    fill_rect(canvas, 4 + dx, 28 + dy, width - 8, 1, 0xae5938);
    fill_rect(canvas, dx, 31 + dy, width, 1, 0);
    if (kind == NoticeHeader::article) {
        draw_article_header(ds, canvas, header);
        return;
    }
    draw_tab(ds, canvas, header);
    copy_pixels(ds, canvas, {4 + header.dx, title_y + header.dy, 138, title_rows}, 4 + dx, title_y + dy, is_letter);
    copy_pixels(ds, canvas, {141 + header.dx, 4 + header.dy, 112, 10}, 140 + added_columns + dx, 4 + dy,
                is_heading_letter);
    copy_pixels(ds, canvas, {143 + header.dx, 14 + header.dy, 110, 16}, 142 + added_columns + dx, 14 + dy, is_letter);
}

inline bool is_scroll_bar_pixel(uint32_t pixel) {
    return viewer_scroll_bar::brown.has(pixel);
}

// Everything that stands on the page, in its place. The footers lie over the page's lower edge and are drawn on their
// own.
inline void draw_page_content(const DsPicture& ds, Canvas& canvas, Offset text) {
    constexpr Rect page{7, 36, 238, 136}; // as wide as the card of a destination, without the corner of the DS page
    const Rect area{page.x + text.dx, page.y + text.dy, page.w, page.h};
    const auto pixel_at = [&](int x, int y) { return ds.at(x, y); };
    const viewer_quest_content::Content content(area, pixel_at, is_letter);

    const FooterPiece left = find_footer_piece(ds.pixels, false);
    const FooterPiece right = find_footer_piece(ds.pixels, true);
    const int footer_row = first_row_of_signs(ds.pixels, left.first_row, left.max_reach);
    const auto is_footer = [&](int x, int y) {
        const bool is_left = y >= footer_row && x < left.max_reach;
        return is_left || (y >= right.first_row && x >= 256 - right.max_reach);
    };
    // The scroll bar has its place further to the right on our page.
    const auto is_scroll_bar = [&](int x, int y) { return x >= 237 + text.dx && is_scroll_bar_pixel(ds.at(x, y)); };
    const int right_by = page.x + text.card_dx() - area.x;
    const int down_by = page.y + notice_shift + text.card_rise() - area.y;
    for (int y = area.y; y < std::min(area.y + area.h, 192); ++y) {
        const int row = y + down_by;
        if (y < 0 || row < 0 || row >= height) {
            continue;
        }
        for (int x = std::max(area.x, 0); x < std::min(area.x + area.w, 256); ++x) {
            const int column = x + right_by;
            if (column < 0 || column >= width || !content.has(x, y)) {
                continue;
            }
            if (is_footer(x, y) || is_scroll_bar(x, y)) {
                continue;
            }
            picture_limits::set_page_pixel(canvas, column, row, ds.at(x, y));
        }
    }
}

// `header` and `text`: where the two parts of the page are; not drawn while they are not on the screen.
// `question` is the box of the open question on the DS screen, empty without one: only it takes a touch then.
inline void draw_notice(const DsPicture& ds, Canvas& canvas, Layout& hits, Offset header, Offset text,
                        NoticeHeader kind = NoticeHeader::quest, Rect question = {}) {
    canvas.assign(static_cast<size_t>(width) * height, clear);
    hits.pieces.clear();
    const bool is_settled = header.rest() && text.rest();
    if (text.on) {
        const int dx = text.card_dx();
        const int dy = text.card_rise();
        // The panel across the width, deep enough to cover the game's own (to its row 174).
        draw_panel(canvas, 1 + dx, notice_body_y + dy, width - 2, notice_bottom - notice_body_y);
        fill_rect(canvas, 4 + dx, notice_body_y + 3 + dy, width - 8, 12, panel_colour);
        const Rect box = is_settled ? question : Rect{};
        draw_page_content(ds, canvas, text);
        copy_pixels(ds, canvas, {237 + text.dx, 33 + text.dy, 16, 134}, 236 + added_columns + dx,
                    33 + notice_shift + dy, is_scroll_bar_pixel);
        if (box.w > 0) {
            hits.map(box, box.x, box.y + notice_shift);
        } else if (is_settled) {
            hits.map({0, 33, 237, 134}, 0, 33 + notice_shift);
            hits.map({237, 33, 19, 134}, 236 + added_columns, 33 + notice_shift);
        }
    }
    if (header.on) {
        draw_notice_header(ds, canvas, header, kind);
    }
    // Over the panel's lower edge, as on the DS; no targets under the question.
    draw_footers(ds.pixels, canvas, is_settled && hits.pieces.size() > 1 ? &hits : nullptr);
}

// A mark of the quest title in a settled notice's header: L and R turn to other quests without going back to the list.
inline uint64_t hash_title(const DsPicture& ds) {
    uint64_t hash = 14695981039346656037ull;
    for (int y = 15; y < 29; ++y) {
        for (int x = 4; x < 142; ++x) {
            hash = (hash ^ (is_letter(ds.at(x, y)) ? x + 1u : 0u)) * 1099511628211ull;
        }
    }
    return hash;
}

} // namespace viewer_pub_cards
