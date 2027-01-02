#pragma once
// Pub > Clan Trials in 16:9. Both windows show the card (dev_menu_cards.hpp); how it comes and goes is in
// dev_pub_trials_movement.hpp.
//
// On the DS the list of trials and each trial's notice are on the lower screen. The upper screen keeps the clan sheet:
// its CLAN TALENTS and its CP decide every trial ("Eligibility: All clan talents must exceed 1"). So the card shows
// both: the game's lower screen in a 4:3 frame at the left, and beside it that block of the clan sheet, at the game's
// own size and in the sheet's own look, read live from the upper screen. The game keeps the list, cursor, scrolling,
// L / R, pages and every choice; touches on the frame reach the game's lower screen.
//
// The game's memory says when the card is up (trials_page), never the pixels.
#include "dev_picture_limits.hpp"
#include "dev_pub_notice.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

namespace viewer_pub_trials {
using Canvas = std::vector<uint32_t>;
using viewer_clan::height;
using viewer_clan::Rect;
using viewer_clan::width;

// ---- Game state (read-only) ----
// The Pub's room stands in the game's list of open parts while the Pub's pages are up. It points at its open list and
// at its open notice. Quest Roster, Current Quests, Clan Trials and Rumors share one kind of list; the low byte of
// kind_field says which it is: 1 Quest Roster, 2 Current Quests, 3 Clan Trials, 0 Rumors.
// What a notice is about: dev_pub_notice.hpp.
// From the list to a notice and back the room changes both pointers in the same frame, so there is always a page.
// Leaving the list for the Pub menu clears its pointer.
constexpr uint32_t room_widget = 0x020f8434;
constexpr uint32_t list_widget = 0x021383fc;
constexpr uint32_t room_list = 0xd0;
constexpr uint32_t room_notice = 0xd4;
constexpr uint32_t kind_field = 0x84;
constexpr uint32_t trials_list_kind = 3;
enum class Page : uint8_t { none, list, notice };

inline Page trials_page(const uint8_t* ram) {
    if (!ram) {
        return Page::none;
    }
    const viewer_shop::Ram memory{ram};
    const auto is_object = [&](uint32_t address, uint32_t handler) {
        return address && address % 4 == 0 && memory.ok(address, kind_field + 4) && memory.u32(address) == handler;
    };
    for (const auto& [room, kind] : viewer_parts::open_parts(memory)) {
        if (kind != room_widget || !memory.ok(room, room_notice + 4)) {
            continue;
        }
        const uint32_t list = memory.u32(room + room_list);
        const uint32_t notice = memory.u32(room + room_notice);
        if (is_object(list, list_widget) && (memory.u32(list + kind_field) & 0xffu) == trials_list_kind) {
            return Page::list;
        }
        if (viewer_pub_notice::subject_of(memory, notice) == viewer_pub_notice::Subject::trial) {
            return Page::notice;
        }
        return Page::none;
    }
    return Page::none;
}

// ---- The card ----
// the game's lower screen (256 x 192) on the card grid
constexpr int page_x = 6;
constexpr int page_y = 12;
constexpr Rect sheet{155, 18, 101, 137}; // CLAN TALENTS heading, four bars, CP (DS upper screen)
constexpr int sheet_x = 270;
constexpr int sheet_y = (height - sheet.h) / 2;
constexpr uint32_t sheet_paper = 0xd3c379;
constexpr uint32_t frame_rim = 0x795637;

// The card without the live pictures (drawn once).
inline void draw_background(Canvas& canvas) {
    viewer_clan::system_paper(nullptr, canvas);
    viewer_clan::card(canvas, 3, 1, width - 6, height - 2);
    viewer_clan::rounded(canvas, page_x - 2, page_y - 2, 256 + 4, 192 + 4, 3, frame_rim);
}

// The sheet's block on the card paper: every pixel but the sheet's own paper colour.
inline void draw_talents(const uint32_t* upper, Canvas& canvas) {
    for (int y = 0; y < sheet.h; ++y) {
        for (int x = 0; x < sheet.w; ++x) {
            const uint32_t pixel = upper[(sheet.y + y) * 256 + sheet.x + x] & 0xffffffu;
            if (pixel != sheet_paper) {
                canvas[static_cast<size_t>(sheet_y + y) * width + sheet_x + x] = pixel;
            }
        }
    }
}

// The 16:9 picture moves the game's edge pieces (the B button, the PAGE strip) out to its edges. The window turns that
// off while this card is up (dev_window_wide_hud), but the card's first frame was drawn before that: there each moved
// group (`ui`, from the runtime) is copied back from the widened picture to its DS place.
inline void restore_moved_groups(Canvas& canvas, const uint32_t* wide, int stride, const viewer_hud::UiLayout* ui) {
    if (!wide || !ui || !ui->valid || stride <= 256 || stride > 448) {
        return;
    }
    const int side_width = (stride - 256) / 2;
    for (int i = 0; i < ui->n && i < viewer_hud::ui_max_groups; ++i) {
        const viewer_hud::UiGroup& group = ui->g[static_cast<size_t>(i)];
        if (group.scene || !group.dx) {
            continue;
        }
        for (int y = std::max(0, group.y0); y <= std::min(191, group.y1); ++y) {
            for (int x = std::max(0, group.x0); x <= std::min(255, group.x1); ++x) {
                const int wide_x = x + group.dx + side_width;
                if (wide_x >= 0 && wide_x < stride) {
                    picture_limits::set_page_pixel(canvas, page_x + x, page_y + y, wide[y * stride + wide_x]);
                }
            }
        }
    }
}

struct Card {
    Canvas canvas;
    viewer_clan::Layout hits;

    void reset() {
        canvas.clear();
        hits.pieces.clear();
    }

    // `sheet_shown`: the upper screen is the clan sheet (viewer_hud::clan_upper). Otherwise the place of the talents
    // stays plain paper. `wide`, `stride` and `ui`: the widened picture and the groups that were moved in it.
    void draw(const uint32_t* upper, const uint32_t* lower, bool sheet_shown, const uint32_t* wide = nullptr,
              int stride = 256, const viewer_hud::UiLayout* ui = nullptr) {
        if (!lower) {
            reset();
            return;
        }
        if (empty_card.empty()) {
            draw_background(empty_card);
        }
        canvas = empty_card;
        hits.pieces.clear();
        for (int y = 0; y < 192; ++y) {
            std::copy_n(lower + y * 256, 256, canvas.data() + static_cast<size_t>(page_y + y) * width + page_x);
        }
        restore_moved_groups(canvas, wide, stride, ui);
        if (upper && sheet_shown) {
            draw_talents(upper, canvas);
        }
        hits.map({0, 0, 256, 192}, page_x, page_y);
    }

private:
    Canvas empty_card;
};
} // namespace viewer_pub_trials
