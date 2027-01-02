#pragma once
// The Judge card after a broken law, in 16:9 battles. Both windows step it once per game picture
// (dev_window_battle_update.hpp).
//
// Once the law is broken the DS replaces the upper screen's law page with another one: the objective in a teal bar and
// six compartments. A clan member knocked out from then on cannot be revived and stands in one of them behind bars. The
// old Judge card would go on showing a law and a privilege that no longer count.
//
//   Page    reads the DS upper screen: which of the two pages it shows, and what stands in the compartments. The page
//           counts only when it has settled (it slides in with a bounce). The compartments are alike, so a pixel that
//           differs from an empty one belongs to the figure or its bars; pose, order and bars are the game's own, live.
//   Popup   when that card opens by itself: a member has gone behind bars.
//   Cards   which card is on the slide. The other one comes only when the first has gone (a law broken while the card
//           is open: it leaves, the new one follows).
//   render  the card, 222 x 80 DS pixels or wider for a long objective. Bar, tab and compartments are drawn here; only
//           the letters and the figures are the game's.
#include "dev_window_law.hpp"

namespace viewer_broken {

using viewer_law::card_clear;
using viewer_law::Font;
using viewer_law::Painter;

// what is read of a compartment: its opening and all above it (figures drop in over the bar)
constexpr int cell_count = 6;
constexpr int cell_width = 32;
constexpr int cell_height = 77;
// where the first one is on the DS upper screen; below arch_end_y all are alike
constexpr int first_cell_x = 12;
constexpr int ds_cell_pitch = 40;
constexpr int ds_cell_y = 0;
constexpr int arch_end_y = 32;
constexpr int covered_y = 68; // the Weak / Immune box covers the page from this row on
constexpr int card_height = 80;
constexpr int min_cell_pitch = 36;
constexpr uint32_t bar_colour = 0x30928a;
constexpr uint32_t bar_edge_colour = 0x184959;
constexpr uint32_t page_colour = 0x206971;
constexpr uint32_t dark_colour = 0x102838;
constexpr uint32_t stone_colour = 0x184959;
constexpr uint32_t dark_stone_colour = 0x183849;
constexpr uint32_t keystone_colour = 0x185969;
constexpr uint32_t sill_colour = 0x186169;
constexpr uint32_t tab_colour = 0x186171;
constexpr uint32_t exclamation_colour = 0x51b29a;
constexpr uint32_t exclamation_shade_colour = 0x207971;
constexpr uint32_t back_wall_colours[5] = {0x185161, 0x185969, 0x186169, 0x186971, 0x207979};
constexpr uint32_t side_wall_colours[6] = {0x185161, 0x185969, 0x186169, 0x186971, 0x207979, 0x288282};
constexpr uint32_t floor_colours[2] = {0x389282, 0x41a28a};
constexpr viewer_law::Ink ink_objective{0x101810, 0x101810, 0xaaba9a};

inline uint32_t pixel_at(const uint32_t* screen, int x, int y) {
    return screen[y * 256 + x] & 0xffffffu;
}

inline bool has_colour(const uint32_t* screen, int x, int y, uint32_t colour) {
    return viewer_hud::close_to(pixel_at(screen, x, y), colour, 3);
}

// A colour of an empty compartment (its picture has thirteen).
inline bool is_empty_colour(uint32_t colour) {
    for (const uint32_t known : {0x102838u, 0x184959u, 0x186971u, 0x389282u, 0x207979u, 0x185969u, 0x288282u, 0x41a28au,
                                 0x183849u, 0x185161u, 0x186169u, 0x206971u, 0x183049u}) {
        if (viewer_hud::close_to(colour, known, 3)) {
            return true;
        }
    }
    return false;
}

// A colour of what is above the openings: bar, words, tab and arches.
inline bool is_above_colour(uint32_t colour) {
    for (const uint32_t known : {bar_colour, 0xaaba9au, 0x101810u, 0x186171u, 0x187979u, 0x187171u, 0x41b29au,
                                 0x51b29au, 0x184151u, 0x186169u, 0x186969u}) {
        if (viewer_hud::close_to(colour, known, 3)) {
            return true;
        }
    }
    return is_empty_colour(colour);
}

// The page after a broken law, at rest and in full light: the bar's last row and the row under its edge, then the
// posts of the compartments. On its way in the same rows are one or more pixels off.
inline bool is_settled(const uint32_t* screen) {
    if (!screen) {
        return false;
    }
    for (const int x : {47, 127, 250}) {
        if (!has_colour(screen, x, 1, bar_colour)) {
            return false; // between the compartments: a figure may be dropping in
        }
    }
    if (!has_colour(screen, 250, 15, bar_colour) || !has_colour(screen, 250, 16, bar_edge_colour) ||
        !has_colour(screen, 250, 17, bar_edge_colour) || !has_colour(screen, 250, 18, page_colour)) {
        return false;
    }
    for (int i = 1; i < cell_count; ++i) {
        if (!has_colour(screen, first_cell_x + ds_cell_pitch * i - 5, 50, stone_colour) ||
            !has_colour(screen, first_cell_x + ds_cell_pitch * i - 2, 50, dark_colour)) {
            return false;
        }
    }
    return true;
}

// The law page, at rest and in full light.
inline bool is_law_page(const uint32_t* screen) {
    if (!screen) {
        return false;
    }
    for (const int x : {31, 140, 250}) {
        if (!has_colour(screen, x, 1, viewer_law::bar_colour)) {
            return false;
        }
    }
    return has_colour(screen, 250, 15, viewer_law::bar_colour) &&
           has_colour(screen, 250, 17, viewer_law::bar_edge_colour);
}

// On the heap: together these are 130 KB, and a window may stand on a test's stack.
using Pixels = std::vector<uint32_t>;

struct Cell {
    bool filled = false;
    // card_clear where the empty compartment shows
    Pixels pixels = Pixels(static_cast<size_t>(cell_width) * cell_height);

    bool operator==(const Cell& other) const { return filled == other.filled && pixels == other.pixels; }
};

struct Page {
    bool broken = false;
    bool law = false; // the law page has been seen since the start (of the battle, or of the loaded save)
    std::array<Cell, cell_count> cells{};

    void reset() { *this = Page{}; }

    int count() const {
        int filled = 0;
        for (const Cell& cell : cells) {
            filled += cell.filled;
        }
        return filled;
    }

    // Once per frame of a battle. False: nothing new.
    bool update(const uint32_t* screen) {
        if (is_law_page(screen)) {
            const bool has_news = broken;
            if (has_news) {
                reset();
            }
            law = true;
            return has_news;
        }
        if (!is_settled(screen)) {
            return false; // sliding, dimmed or another page: what was read stays
        }
        const bool is_first = !broken;
        broken = true;
        // the box comes and goes in one frame
        const bool is_covered = !has_colour(screen, first_cell_x + ds_cell_pitch - 5, covered_y + 2, stone_colour);
        const int rows = is_covered ? covered_y - ds_cell_y : cell_height;
        learn(screen, rows, is_first);
        bool has_news = is_first;
        for (int i = 0; i < cell_count; ++i) {
            Cell& known = cells[static_cast<size_t>(i)];
            Cell seen = read(screen, i, rows);
            // Under the box: the rows known from before, unless this figure is a new one.
            if (is_covered && seen.filled && known.filled) {
                const auto first_covered = static_cast<std::ptrdiff_t>(rows) * cell_width;
                std::copy(known.pixels.begin() + first_covered, known.pixels.end(),
                          seen.pixels.begin() + first_covered);
            }
            if (!(seen == known)) {
                known = seen;
                has_news = true;
            }
        }
        return has_news;
    }

private:
    // An empty compartment as the game draws it, and how many of its rows have been seen.
    Pixels empty_ = Pixels(static_cast<size_t>(cell_width) * cell_height);
    int known_rows_ = 0;
    // The page above the openings (bar, words, tab and arches), and what stands there now if it is not that.
    Pixels page_above_ = Pixels(static_cast<size_t>(256) * arch_end_y);
    Pixels candidate_above_ = page_above_;
    bool is_above_known_ = false;
    int candidate_pictures_ = 0;

    static uint32_t at(const uint32_t* screen, int cell_index, int x, int y) {
        return viewer_broken::pixel_at(screen, first_cell_x + ds_cell_pitch * cell_index + x, ds_cell_y + y);
    }

    void learn(const uint32_t* screen, int rows, bool is_first) {
        if (is_first) {
            is_above_known_ = false;
        }
        learn_above(screen);
        // filled from the left: the last one is the likeliest
        for (int i = cell_count - 1; i >= 0 && known_rows_ < rows; --i) {
            learn_empty_cell(screen, i, rows);
        }
    }

    // Above the openings each compartment has its own picture (words, tab): the page as it came. A figure only drops
    // through; if something else stays there it is the page's. A save loaded while one is dropping: once it is through.
    void learn_above(const uint32_t* screen) {
        constexpr int pictures_to_believe = 30;
        const auto is_page_colour = [](uint32_t pixel) { return is_above_colour(pixel & 0xffffffu); };
        if (!is_above_known_ && std::all_of(screen, screen + page_above_.size(), is_page_colour)) {
            std::copy(screen, screen + page_above_.size(), page_above_.begin());
            is_above_known_ = true;
        }
        if (is_above_known_ && std::equal(page_above_.begin(), page_above_.end(), screen)) {
            candidate_pictures_ = 0;
        } else if (!candidate_pictures_ || !std::equal(candidate_above_.begin(), candidate_above_.end(), screen)) {
            std::copy(screen, screen + candidate_above_.size(), candidate_above_.begin());
            candidate_pictures_ = 1;
        } else if (++candidate_pictures_ >= pictures_to_believe) {
            page_above_ = candidate_above_;
            is_above_known_ = true;
            candidate_pictures_ = 0;
        }
    }

    // If nobody stands in this compartment.
    void learn_empty_cell(const uint32_t* screen, int cell_index, int rows) {
        for (int y = arch_end_y; y < rows; ++y) {
            for (int x = 0; x < cell_width; ++x) {
                if (!is_empty_colour(at(screen, cell_index, x, y))) {
                    return;
                }
            }
        }
        for (int y = arch_end_y; y < rows; ++y) {
            for (int x = 0; x < cell_width; ++x) {
                empty_[static_cast<size_t>(y) * cell_width + x] = at(screen, cell_index, x, y);
            }
        }
        known_rows_ = rows;
    }

    // Does the page itself have this pixel there, without a figure?
    bool is_page_pixel(uint32_t pixel, int cell_index, int x, int y) const {
        if (y < arch_end_y && !is_above_known_) {
            return is_above_colour(pixel);
        }
        if (y < arch_end_y) {
            const int screen_x = first_cell_x + ds_cell_pitch * cell_index + x;
            return pixel == (page_above_[static_cast<size_t>(y) * 256 + static_cast<size_t>(screen_x)] & 0xffffffu);
        }
        return y < known_rows_ ? pixel == empty_[static_cast<size_t>(y) * cell_width + x] : is_empty_colour(pixel);
    }

    Cell read(const uint32_t* screen, int cell_index, int rows) const {
        Cell found;
        std::fill(found.pixels.begin(), found.pixels.end(), card_clear);
        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < cell_width; ++x) {
                const uint32_t pixel = at(screen, cell_index, x, y);
                if (!is_page_pixel(pixel, cell_index, x, y)) {
                    found.pixels[static_cast<size_t>(y) * cell_width + x] = pixel;
                    found.filled = true;
                }
            }
        }
        return found;
    }
};

// The game's message box ("You've lost the protection of your judge! ..."): its plain rows on the DS lower screen.
inline bool has_message_box(const uint32_t* lower) {
    if (!lower) {
        return false;
    }
    int rows = 0;
    for (int y = 40; y < 152; ++y) {
        int run_length = 0;
        int longest_run = 0;
        for (int x = 0; x < 256; ++x) {
            run_length = pixel_at(lower, x, y) == 0x247d86 ? run_length + 1 : 0;
            longest_run = std::max(longest_run, run_length);
        }
        if (longest_run >= 40 && ++rows >= 8) {
            return true;
        }
    }
    return false;
}

// A menu, an HP card, the attack preview or a button of the game is on screen (all of them are pieces the runtime
// moves).
inline bool has_game_pieces(const viewer_hud::UiLayout& ui) {
    for (int i = 0; i < ui.n; ++i) {
        if (!ui.g[static_cast<size_t>(i)].scene) {
            return true;
        }
    }
    return false;
}

// The card opens by itself, once, when a member goes behind bars, and leaves again:
//  - knocked out later: at once, with the figure dropping in as on the DS;
//  - at the violation itself: after the game's words and its message box, with the figure at rest.
// It never stands beside something to read (`is_busy`: a menu, a card or the attack preview; or the message box): it
// leaves or waits, and what has waited too long is not shown any more. A button, click or touch sends it away and goes
// to the game as always.
struct Popup {
    // Frames, the slide in included. The DS lets a member drop in and closes the bars in 42 frames, with nothing else
    // on screen; the next turn begins about 140 frames after the first sight. 100 and the slide out stay inside that
    // pause.
    static constexpr int stay_pictures = 100;
    static constexpr int stay_at_violation = 70;
    static constexpr int stay_with_new_one = 60;
    static constexpr int max_wait = 90;
    // How many frames in a row a piece must be up before it ends the violation's words.
    static constexpr int min_menu_pictures = 12;
    // How long there must be fewer figures before one has really left its compartment.
    static constexpr int min_gone_pictures = 60;

    int left = 0;             // frames it still stays
    int known_members = -1;   // members behind bars so far; -1: the page has not been seen yet
    int waiting_pictures = 0; // frames left to begin showing the new ones; 0: nobody new
    // A button or the pointer went down since the last frame. The window notes it at the moment of the press: a short
    // tap is over again before the next frame, and a look at the buttons that are held then would miss it.
    bool player_input = false;
    bool has_words = false;    // the violation's words are up
    bool has_seen_box = false; // its message box has been seen

    void reset() { *this = Popup{}; }

    // Once per frame of a battle. True: the card is up.
    bool step(const Page& page, bool is_busy, bool has_message) {
        const bool is_pressed = player_input;
        player_input = false;
        if (!page.broken) { // the law stands
            reset();
            if (page.law) {
                known_members = 0;
            }
            return false;
        }
        const int members = page.count();
        if (known_members < 0) {
            begin_without_law_page(members);
            return false;
        }
        if (!was_broken_) {
            was_broken_ = true;
            has_words = true;
        }
        if (has_words) {
            follow_words(members, is_busy, has_message);
        }
        const bool has_new_member = count_members(members);
        const bool must_stand_aside = is_busy || has_message;
        if (left > 0) {
            waiting_pictures = 0;
            left = must_stand_aside || is_pressed ? 0 : left - 1;
        } else if (waiting_pictures > 0 && !has_words) {
            open_or_wait(has_new_member, must_stand_aside, is_pressed);
        }
        return left > 0;
    }

private:
    // The law page was not seen before. Somebody is behind bars: a save loaded in between, those are not new. Nobody
    // yet: it may be breaking just now.
    void begin_without_law_page(int members) {
        known_members = members;
        was_broken_ = true;
        has_words = is_unread_ = members == 0;
    }

    // The violation's words and its message box, until both have gone or a menu is up.
    void follow_words(int members, bool is_busy, bool has_message) {
        has_seen_box = has_seen_box || has_message;
        // One stray piece is no menu: the word itself, swinging away, was moved for six frames once, and the card never
        // came.
        busy_pictures_ = is_busy && !has_message ? busy_pictures_ + 1 : 0;
        const bool is_menu_up = busy_pictures_ >= min_menu_pictures;
        const bool is_box_read = has_seen_box && !has_message;
        if (is_menu_up || (is_box_read && is_busy)) {
            waiting_pictures = 0; // a menu is up already: too late
        }
        // A card that still leaves as the law breaks (nobody is behind bars yet) does not end the words.
        if (is_box_read || (is_menu_up && (has_seen_box || members > 0 || is_unread_))) {
            has_words = false;
        }
    }

    // True: one more than before. A figure that is hidden for a moment is not a new one later.
    bool count_members(int members) {
        const bool has_new_member = members > known_members;
        if (has_new_member) {
            waiting_pictures = max_wait;
            if (left > 0) {
                left = std::max(left, stay_with_new_one);
            }
        }
        fewer_pictures_ = members < known_members ? fewer_pictures_ + 1 : 0;
        if (has_new_member || fewer_pictures_ >= min_gone_pictures) {
            known_members = members;
            fewer_pictures_ = 0;
        }
        return has_new_member;
    }

    void open_or_wait(bool has_new_member, bool must_stand_aside, bool is_pressed) {
        if (is_pressed) {
            waiting_pictures = 0;
        } else if (must_stand_aside) {
            --waiting_pictures;
        } else {
            left = has_new_member ? stay_pictures : stay_at_violation;
            waiting_pictures = 0;
        }
    }

    bool was_broken_ = false;
    bool is_unread_ = false;
    int fewer_pictures_ = 0;
    int busy_pictures_ = 0;
};

struct Cards {
    Page page;
    Popup popup;
    bool shown = false; // the card on the slide is the one after a broken law

    // One slide step per game frame. The card that no longer fits leaves first.
    void step(unsigned& slide, bool is_open, unsigned last_step) {
        if (slide == 0) {
            shown = page.broken;
        }
        if (is_open && shown == page.broken) {
            if (slide < last_step) {
                ++slide;
            }
        } else if (slide > 0) {
            --slide;
        }
    }
};

inline int card_width(const char* objective, const Font& font, int base_width) {
    if (!font.ok()) {
        return base_width;
    }
    return std::clamp(viewer_law::card_objective_x + viewer_law::card_text_width(font, objective) +
                          viewer_law::card_objective_margin,
                      base_width, base_width + viewer_law::card_max_objective_extra);
}

constexpr int opening_height = 43;

// The inside of a compartment: walls and floor in steps of light, as deep as the game's.
inline uint32_t inside_colour(int x, int y) {
    const bool is_back_wall = x >= 9 && x < 23;
    const int floor_row = y - 23;
    const int is_odd = (x + y) % 2;
    if (floor_row >= 1 && std::abs(2 * x - 31) <= 14 + floor_row) {
        return floor_colours[floor_row < 8 || (floor_row < 10 && is_odd) ? 0 : 1];
    }
    if (is_back_wall && y < 23) {
        return back_wall_colours[std::clamp((y + is_odd - 1) / 5, 0, 4)];
    }
    if (is_back_wall && y == 23) {
        return sill_colour;
    }
    return side_wall_colours[std::clamp((y + is_odd - 1) / 7, 0, 5)];
}

// The posts at both sides, the lintel and the threshold. `left` and `top` are the opening's upper left corner.
inline void draw_cell_frame(const Painter& painter, int left, int top) {
    for (int y = -1; y <= opening_height; ++y) {
        for (const int x : {-2, -1, 32, 33}) {
            painter.put(left + x, top + y, x == -1 || x == 32 ? dark_colour : dark_stone_colour);
        }
    }
    for (int x = -2; x < 34; ++x) {
        painter.put(left + x, top - 1, dark_colour);
        painter.put(left + x, top + opening_height, dark_colour);
        painter.put(left + x, top + opening_height + 1, x > 4 && x < 27 ? dark_stone_colour : dark_colour);
        painter.put(left + x, top + opening_height + 2, dark_colour);
    }
}

// The arch over the opening: a flat fan of stones with a keystone. Row 0 is its highest.
inline uint32_t arch_colour(int x, int y) {
    const double dx = x - 15.5;
    const double dy = (12 - y) * 1.45;
    if (std::fabs(dx) < 3) {
        const bool is_keystone_light = (y == 3 || y == 4) && std::fabs(dx) < 2;
        return is_keystone_light ? keystone_colour : std::fabs(dx) > 2 ? dark_colour : dark_stone_colour;
    }
    const double radius = std::sqrt(dx * dx + dy * dy);
    const double angle = std::atan2(dy, dx) * 57.29577951308232;
    bool is_joint = false;
    for (const int joint_angle : {24, 46, 68, 112, 134, 156}) {
        is_joint = is_joint || std::fabs(angle - joint_angle) < 3.2;
    }
    if (radius > 16.3 || is_joint || (radius > 7.5 && radius < 8.8)) {
        return dark_colour;
    }
    return radius > 8.8 ? stone_colour : dark_stone_colour;
}

inline bool is_in_arch(int x, int y) {
    const double dx = x - 15.5;
    const double dy = (12 - y) * 1.45;
    return std::sqrt(dx * dx + dy * dy) <= 17.8;
}

inline void draw_cell(const Painter& painter, int left, int top) {
    for (int y = 0; y < opening_height; ++y) {
        for (int x = 0; x < cell_width; ++x) {
            painter.put(left + x, top + y, inside_colour(x, y));
        }
    }
    draw_cell_frame(painter, left, top);
    for (int y = 0; y < 12; ++y) {
        for (int x = -2; x < 34; ++x) {
            if (is_in_arch(x, y)) {
                painter.put(left + x, top - 13 + y, arch_colour(x, y));
            }
        }
    }
}

// The round tab at the card's upper left corner: disc, light ring and the ring's edge, with the "!" on it.
inline void draw_exclamation_tab(const Painter& painter) {
    for (int y = 0; y < 26; ++y) {
        for (int x = 0; x < 30; ++x) {
            const int distance_squared = (x - 9) * (x - 9) + (y - 5) * (y - 5);
            const bool is_ring = 4 * distance_squared <= 33 * 33;
            const bool is_ring_edge = 4 * distance_squared <= 37 * 37 && y >= 16;
            if (distance_squared <= 13 * 13) {
                painter.put(x, y, tab_colour);
            } else if (is_ring || is_ring_edge) {
                painter.put(x, y, is_ring ? bar_colour : bar_edge_colour);
            }
        }
    }
    for (int y = 0; y < 13; ++y) {
        for (int x = 0; viewer_law::exclamation_mark[y][x]; ++x) {
            if (viewer_law::exclamation_mark[y][x] == '#') {
                painter.put(8 + x, 4 + y, exclamation_shade_colour);
                painter.put(7 + x, 3 + y, exclamation_colour);
            }
        }
    }
}

// Who stands in a compartment, in the game's own pixels, one row higher than on the DS like the rest.
inline void draw_figure(const Painter& painter, const Cell& cell, int left) {
    for (int y = 0; y < cell_height; ++y) {
        for (int x = 0; x < cell_width; ++x) {
            if (const uint32_t pixel = cell.pixels[static_cast<size_t>(y) * cell_width + x]; pixel != card_clear) {
                painter.put(left + x, ds_cell_y - 1 + y, pixel);
            }
        }
    }
}

// The law card's round corners and dark outline.
inline void cut_to_card_shape(const Painter& painter, uint32_t* pixels, int width, int height) {
    const auto is_inside = [&](int x, int y) { return viewer_law::card_inside(x, y, width, height); };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if (!is_inside(x, y)) {
                pixels[static_cast<size_t>(y) * width + x] = card_clear;
            } else if (!is_inside(x - 1, y) || !is_inside(x + 1, y) || !is_inside(x, y - 1) || !is_inside(x, y + 1)) {
                painter.put(x, y, dark_colour);
            }
        }
    }
}

inline void render(const Page& page, const char* objective, const Font& font, uint32_t* pixels, int width, int height) {
    if (!pixels || width <= 0 || height <= 0) {
        return;
    }
    const Painter painter{pixels, width, height};
    painter.box(0, 0, width, height, card_clear);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            painter.put(x, y, y < 16 ? bar_colour : y < 18 ? bar_edge_colour : page_colour);
        }
    }
    if (font.ok()) {
        viewer_law::card_text(painter, font, viewer_law::card_objective_x, 0, objective, ink_objective,
                              width - viewer_law::card_objective_margin);
    }
    // Six compartments side by side, a little closer than on the DS while the card is narrower than the screen.
    const int cell_pitch =
        std::min(ds_cell_pitch, min_cell_pitch + std::max(0, width - viewer_hud::law_card_w) / (cell_count - 1));
    const int top = 32;
    const int left = (width - (cell_pitch * (cell_count - 1) + cell_width + 4)) / 2 + 2;
    for (int i = 0; i < cell_count; ++i) {
        draw_cell(painter, left + cell_pitch * i, top);
    }
    draw_exclamation_tab(painter);
    for (int i = 0; i < cell_count; ++i) {
        const Cell& cell = page.cells[static_cast<size_t>(i)];
        if (cell.filled) {
            draw_figure(painter, cell, left + cell_pitch * i);
        }
    }
    cut_to_card_shape(painter, pixels, width, height);
}

} // namespace viewer_broken
