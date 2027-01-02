#pragma once
#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"

// The map remains live behind the three System commands. Read both labels and
// selection from the current lower screen, including disabled command colours.
namespace viewer_system_menu {
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn System box right of the centre arrives one
// column further right than in the old picture (frame corner 181 -> 182, labels 184 -> 185).
using namespace viewer_clan;
constexpr uint32_t transparent = 0xffffffffu;
constexpr Rect bounds{246, 2, 125, 87};
// The game makes both menus as wide as their words and lets them rest against x 252: the Main Menu is 80 wide in
// English and 100 in French, System 72 and 78. The window itself says which menu it is, in every language and while
// it opens and closes: the numbers of its three commands (System: 9029 Save, 9030 Load, 9032 Config).
constexpr int main_width = 80;
constexpr int system_width = 72;

struct Commands {
    bool main = false;
    bool system = false;
    bool open = false;
    bool opening = false; // from the moment the game makes the window; its first pixels come about five pictures later
    int row = -1;
    Rect box{};
    bool closing = false; // it shrinks away, up to its last picture
    bool back = false;    // the menu closes because the player went back (B), not for a chosen command

    // English keeps its own tests on the picture; these are for the other sizes.
    bool other_main() const { return main && box.w != main_width; }

    bool other_system() const { return system && box.w != system_width; }
};

inline Commands commands(viewer_shop::Ram r) {
    Commands found;
    if (!r.p) {
        return found;
    }
    const uint32_t manager = r.u32(0x021299ec);
    uint32_t node = r.ok(manager, 4) ? r.u32(manager) : 0;
    for (int count = 0; count < 64 && node && !(node & 3) && r.ok(node, 0x834); ++count, node = r.u32(node + 4)) {
        if (!r.u32(node + 0x270) || r.u16(node + 0x68c) != 0x0303 || r.u16(node + 0x12) != 4 ||
            r.u16(node + 0x10) + r.u16(node + 0x14) != 252) {
            continue;
        }
        const uint32_t first = r.u32(node + 0x69c);
        const uint32_t third = r.u16(node + 0x6a0);
        const bool main = first == 0x00010000 && third == 2 && r.u16(node + 0x16) == 65;
        const bool system = first == 0x23462345 && third == 0x2348 && r.u16(node + 0x16) == 56;
        const int row = r.u8(node + 0x68e);
        if ((!main && !system) || row > 2) {
            continue;
        }
        if (found.main || found.system) {
            return {};
        }
        found = {main,  system, r.u32(0x021299f0) == node && r.u32(node + 0x270) == 0x16,
                 false, row,    {r.u16(node + 0x10), r.u16(node + 0x12), r.u16(node + 0x14), r.u16(node + 0x16)}};
        found.opening = !found.open && r.u32(node + 0x1a0) == 1;
        found.closing = !found.open && r.u32(node + 0x1a0) == 3;
        // Its answer: 1 a command, 2 back. So in all 13 recorded closings, English, French and Spanish.
        found.back = !found.open && r.u16(node + 0x830) == 2;
    }
    return found;
}

// The System window of another size on the picture, complete with its words; `shade` darkens the colours for a fade.
// Its bright left edge is at box.x+2, as in English; the picture has it exactly where the window's numbers say
// (dev_wide_clip.hpp), so there is no search for it.
template <class Shade>
inline bool drawn(const uint32_t* lower, const Commands& c, Shade shade) {
    if (!c.other_system()) {
        return false; // a window that closes is still complete for one picture
    }
    const auto rgb = [&](int x, int y) { return picture_limits::ds_pixel(lower, x, y); };
    const uint32_t window_ground = shade(0x963c2cu);
    const int x = c.box.x;
    if (rgb(x + 2, 10) != shade(0xef6545u) || rgb(x + 21, 59) != 0 ||
        rgb(x + 10, 16 + 16 * c.row) != shade(0xffffa6u)) {
        return false;
    }
    for (int row = 0; row < 3; ++row) {
        if (rgb(x + c.box.w - 5, 16 + 16 * row) != window_ground) {
            return false;
        }
        bool word = false;
        for (int i = x + 16; i < x + 41 && !word; ++i) {
            word = rgb(i, 16 + 16 * row) != window_ground;
        }
        if (!word) {
            return false;
        }
    }
    return true;
}

// Left edge of the card: it always covers the game's own box underneath.
inline int card_left(const Rect& box) {
    return 246 - (box.w ? std::max(0, (180 - box.x) * 9 + 7) / 8 : 0);
}

inline bool matches(const uint32_t* lower) {
    auto rgb = [&](int x, int y) { return picture_limits::ds_pixel(lower, x, y); };
    constexpr uint32_t ground = 0x963c2c;
    // Frame corners, open space beyond the three labels and a glyph in every row.
    if (rgb(182, 10) != 0xef6545 || rgb(200, 59) != 0 || rgb(238, 15) != ground || rgb(238, 33) != ground ||
        rgb(238, 50) != ground) {
        return false;
    }
    return rgb(198, 15) != ground && rgb(197, 31) != ground && rgb(197, 49) != ground;
}

inline bool matches(const uint32_t* lower, const Commands& c) {
    return c.other_system() ? drawn(lower, c, [](uint32_t v) { return v; }) : matches(lower);
}

inline void quick_card(const DrawData& data, std::vector<uint32_t>& c, int left = 246) {
    const int more = 246 - left;
    c.assign(width * height, transparent);
    rounded(c, left, 4, 125 + more, 85, 6, 0x795637);
    card(c, left, 2, 125 + more, 85);
    rounded(c, left + 3, 5, 119 + more, 22, 4, 0x813e2c);
    band(c, left + 8, 25, 109 + more, 1, 0xb77b48);
    label(c, data, left + 8, 6, data.word(viewer_words::system), 0x532b23, 0x8b4630, 0xffdda2);
    rounded(c, left + 4, 29, 117 + more, 53, 4, 0xa35b3c);
}

// The card while it opens or closes: the same parts in any size, without words, as the game's own box.
inline void moving_card(std::vector<uint32_t>& c, const Rect& r) {
    c.assign(width * height, transparent);
    rounded(c, r.x, r.y + 2, r.w, r.h - 2, 6, 0x795637);
    card(c, r.x, r.y, r.w, r.h - 2);
    const int head = 22 * r.h / bounds.h;
    const int body = r.h - 12 - head;
    if (r.w < 16 || head < 3 || body < 3) {
        return;
    }
    rounded(c, r.x + 3, r.y + 3, r.w - 6, head, 4, 0x813e2c);
    rounded(c, r.x + 4, r.y + 5 + head, r.w - 8, body, 4, 0xa35b3c);
}

inline void compose(const uint32_t* lower, const DrawData& data, std::vector<uint32_t>& c, Layout& hits,
                    Rect box = {180, 4, system_width, 56}) {
    const int left = card_left(box);
    const int first = left + 6;
    const int half = 308 - first;
    const int words = box.w == system_width ? 52 : box.w - 8;
    hits.pieces.clear();
    quick_card(data, c, left);
    for (int row = 0; row < 3; ++row) {
        const int sy = 8 + 16 * row;
        const int dy = 30 + 17 * row;
        if (picture_limits::ds_pixel(lower, box.x + 10, sy + 8) == 0xffffa6) {
            rounded(c, first, dy, 365 - first, 17, 3, 0x954a2a);
        }
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < words; ++x) {
                const uint32_t ink = picture_limits::ds_pixel(lower, box.x + 5 + x, sy + y);
                if (ink != 0x963c2c) {
                    picture_limits::set_page_pixel(c, first + 3 + x, dy + y, ink);
                }
            }
        }
        // Both halves of the wider command are the same native button.
        hits.map({box.x + 4, sy, half, 16}, first, dy);
        hits.map({box.x + 4, sy, 56, 16}, 308, dy);
    }
}
} // namespace viewer_system_menu
