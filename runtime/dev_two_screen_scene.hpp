#pragma once
// A Scion's summon is one picture over both DS screens. The game draws the lower half and the upper half in turn with
// its main engine, keeps a copy of each (display capture, mixed with the copy before) and lets the other engine show
// the copy of the half that is not being drawn.
// This file recognises such a scene from the registers and builds the same picture in 16:9: the DS's own two screens in
// the middle, and at both sides the wider 3D picture, kept, mixed and faded by the rules of the DS.
// The two halves meet here without the DS's hinge between them. So both are changed together, see Picture::finish().
// Called by dev_video.cpp once per finished picture. Presentation only: the game reads nothing of it.
#include "dev_picture_width.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

namespace two_screen_scene {

constexpr int ds_width = 256;
constexpr int half_rows = 192;
constexpr int width = picture_width::widest;
constexpr int rows = 2 * half_rows;
constexpr int side_width = (width - ds_width) / 2;

struct Engine {
    uint32_t display = 0;       // DISPCNT
    uint16_t blend = 0;         // BLDCNT
    uint16_t master = 0;        // MASTER_BRIGHT
    uint8_t fade = 0;           // BLDY
};

struct Registers {
    Engine main, sub;           // engine A and engine B
    uint32_t capture = 0;       // DISPCAPCNT
    bool main_above = false;    // POWCNT1: engine A is on the upper screen
};

constexpr uint32_t capture_runs = 1u << 31; // DISPCAPCNT, gone when the capture is done

// Is this picture a half of a scene over both screens? A scene begins with a capture. When the game is late, it shows the
// same half once more without a new capture; all the rest stays, and so does the scene (`was_scene`). A scene that is
// broken off (a reset, a loaded state, the end of the battle) is over with the first picture that has other registers.
inline bool is_scene(const Registers& now, bool was_scene) {
    constexpr uint32_t mixes_with_kept = 1u << 30;             // the new picture and memory, not one of them
    constexpr uint32_t other_sources = 3u << 24;               // 3D alone, or the display FIFO
    constexpr uint32_t shows_3d = 1u << 3 | 1u << 8;           // BG0 is the 3D picture, and it is on
    constexpr uint32_t background_mode = 7;
    constexpr uint32_t bitmap_mode = 5;                        // the kept half is a bitmap
    return (was_scene || (now.capture & capture_runs)) &&
           (now.capture & (mixes_with_kept | other_sources)) == mixes_with_kept &&
           (now.main.display & shows_3d) == shows_3d &&
           (now.sub.display & background_mode) == bitmap_mode;
}

// ---- the DS's arithmetic ----
// A picture of the scene has 160,000 pixels beside the DS's own, so the three channels of a colour are worked out at
// once: red, green and blue, six bits each, stand in one number ten bits apart. No step below needs more than ten bits.

constexpr uint32_t each = 1u | 1u << 10 | 1u << 20; // a small number times this is that number in all three channels

inline uint32_t from_drawn(uint32_t colour) { // the 3D engine keeps one channel per byte
    return (colour & 63u) | (colour >> 8 & 63u) << 10 | (colour >> 16 & 63u) << 20;
}
inline uint32_t from_kept(uint32_t kept) { // the DS's memory format, five bits per channel
    return (kept & 31u) << 1 | (kept >> 5 & 31u) << 11 | (kept >> 10 & 31u) << 21;
}
inline uint32_t to_window(uint32_t channels) { // 0xRRGGBB with eight bits each
    const uint32_t eight = channels << 2 | (channels >> 4 & 3 * each);
    return (eight & 255u) << 16 | (eight >> 10 & 255u) << 8 | (eight >> 20 & 255u);
}

// A fade to white or black in sixteenths.
struct Fade {
    unsigned scale = 16, offset = 0;
    uint32_t operator()(uint32_t channels) const { return (channels * scale + offset * each) >> 4 & 63 * each; }
};

// The DS adds or takes away so many sixteenths of the way. It rounds that part, differently (`rounding`) in the layer
// fade and in the brightness of the screen. Here both are one multiplication for the whole colour.
inline Fade brighter(unsigned sixteenths, unsigned rounding) {
    return {16 - sixteenths, 63 * sixteenths + rounding};
}
inline Fade darker(unsigned sixteenths, unsigned rounding) {
    return {16 - sixteenths, 15 - rounding};
}

// The fade of single layers (BLDCNT, BLDY), as it acts on the layer with this first-target bit.
inline Fade layer_fade(const Engine& engine, unsigned layer_bit) {
    const unsigned effect = (engine.blend >> 6) & 3u;
    const unsigned sixteenths = std::min<unsigned>(16, engine.fade);
    if (!(engine.blend & layer_bit) || effect < 2) {
        return {};
    }
    return effect == 2 ? brighter(sixteenths, 8) : darker(sixteenths, 7);
}

// The brightness of the whole screen (MASTER_BRIGHT).
inline Fade screen_fade(const Engine& engine) {
    const unsigned mode = engine.master >> 14;
    const unsigned sixteenths = std::min<unsigned>(16, engine.master & 31u);
    if (mode == 1) {
        return brighter(sixteenths, 0);
    }
    return mode == 2 ? darker(sixteenths, 15) : Fade{};
}

// The capture's mix of the new picture with the kept one, in sixteenths of each. It works with five bits per channel.
struct Mix {
    unsigned new_part, kept_part;
    explicit Mix(uint32_t capture)
        : new_part(std::min(16u, capture & 31u)), kept_part(std::min(16u, (capture >> 8) & 31u)) {}

    uint16_t operator()(uint32_t fresh, uint32_t kept) const {
        const auto five_bits = [](uint32_t channels) { return channels >> 1 & 31 * each; };
        const uint32_t sum = five_bits(fresh) * new_part + five_bits(kept) * kept_part + 8 * each;
        const uint32_t mixed = sum >> 4 & 63 * each;
        const uint32_t too_bright = mixed >> 5 & each; // 32 or more: becomes 31
        const uint32_t result = mixed | too_bright * 31;
        return static_cast<uint16_t>((result & 31u) | (result >> 10 & 31u) << 5 | (result >> 20 & 31u) << 10);
    }
};

// ---- the picture ----

// The step from the last row of the upper half to the first row of the lower one, beyond what the neighbouring rows do.
// 0 to 255, the average of all columns.
struct Step {
    double brightness; // positive: the lower half is brighter as a whole
    double pixels;     // how much the single pixels differ, brighter or darker: also counts a figure cut at the middle
};
inline Step step_between_halves(const uint32_t* scene) {
    const auto step_below = [&](int row) {
        const uint32_t* above = scene + row * width;
        const uint32_t* below = above + width;
        const auto green = [](uint32_t pixel) { return static_cast<int>(pixel >> 8 & 255u); };
        Step step{0, 0};
        for (int x = 0; x < width; ++x) {
            const int change = green(below[x]) - green(above[x]);
            step.brightness += static_cast<double>(change) / width;
            step.pixels += static_cast<double>(std::abs(change)) / width;
        }
        return step;
    };
    constexpr int last_upper_row = half_rows - 1;
    Step step = step_below(last_upper_row);
    for (const int distance : {-2, -1, 1, 2}) {
        const Step neighbour = step_below(last_upper_row + distance);
        step.brightness -= neighbour.brightness / 4;
        step.pixels -= neighbour.pixels / 4;
    }
    return step;
}

struct Columns {
    int first, end;
};
constexpr std::array<Columns, 2> both_sides{{{0, side_width}, {side_width + ds_width, width}}};
constexpr std::array<Columns, 1> all_columns{{{0, width}}};

// Calls `work(x)` for every column, in groups of eight: GCC turns a short loop of fixed length into vector instructions
// at the optimisation level of our packages, a long one it does not.
template<class Work>
void for_columns(Columns columns, Work work) {
    constexpr int group = 8;
    int x = columns.first;
    for (; x + group <= columns.end; x += group) {
        for (int i = 0; i < group; ++i) {
            work(x + i);
        }
    }
    for (; x < columns.end; ++x) {
        work(x);
    }
}

class Picture {
public:
    using Half = std::array<uint16_t, width * half_rows>;

    // What the next pictures are mixed with. It goes into the save states.
    struct Kept {
        std::array<Half, 2> halves{};          // the upper and the lower half
        std::array<unsigned, 2> captured_as{}; // the number of the capture each of them comes from
        unsigned captures = 0;                 // counted since the scene began
    };

    // A new scene starts with nothing kept: black, as the game has faded both screens before it.
    void start() {
        drawn_.assign(static_cast<size_t>(width) * rows, 0);
        shown_ = waiting_ = drawn_;
        has_waiting_ = false;
        kept_ = std::make_unique<Kept>();
        pictures_held_ = 0;
    }

    // `wide_row(y)`: this picture's wider 3D row with the light background already on it, or nullptr while the 3D
    // engine still draws the normal width. `parts`: the columns to build.
    template<class WideRow, class Parts>
    void add(const Registers& now, WideRow wide_row, const Parts& parts) {
        const int main_half = now.main_above ? 0 : 1;
        prepare_fades(now);
        count_captures(now, main_half);
        static constexpr std::array<uint32_t, width> black{};
        for (int y = 0; y < half_rows; ++y) {
            const uint32_t* wide = wide_row(y);
            if (!wide) {
                wide = black.data();
            }
            for (const Columns& columns : parts) {
                show_kept_row(1 - main_half, y, columns);
                add_main_row(now, main_half, y, wide, columns);
            }
        }
    }

    // The middle is always the DS's own two screens, with everything the game puts over the scene.
    void set_middle(const uint32_t* upper_screen, const uint32_t* lower_screen) {
        for (int y = 0; y < half_rows; ++y) {
            std::copy_n(upper_screen + y * ds_width, ds_width, drawn_row(0, y) + side_width);
            std::copy_n(lower_screen + y * ds_width, ds_width, drawn_row(1, y) + side_width);
        }
    }

    // Call it when sides and middle are drawn. The game draws the lower half, then the upper half of the same step (a
    // fade gives both the same strength). The DS shows each as soon as it is there, so every other picture has halves
    // of two steps, with a visible line where they meet. Such a picture is held back: each half still changes as often
    // as on the DS, the lower one a picture later.
    // A flash can begin between the two halves. Then the next picture has both with the flash, and it is shown instead.
    void finish() {
        constexpr int longest_hold = 3;     // whatever the game does, the scene does not stand still
        constexpr double small_step = 6;    // clouds that do not fit together stay below this, a flash is far above
        const double step = std::abs(step_between_halves(drawn_.data()).brightness);
        if (has_waiting_) {
            if (waiting_step_ < step) {
                std::swap(drawn_, waiting_);
            }
            show_drawn();
        } else if (is_same_step_ && step > small_step) {
            std::swap(drawn_, waiting_);
            waiting_step_ = step;
            has_waiting_ = true;
        } else if (is_same_step_ || pictures_held_ >= longest_hold) {
            show_drawn();
        } else {
            ++pictures_held_;
        }
    }

    // After a loaded state there is no finished picture yet, only what was kept. Then set_middle() and show_drawn().
    void draw_only_kept() {
        kept_layer_fade_ = kept_screen_fade_ = Fade{};
        for (int half = 0; half < 2; ++half) {
            for (int y = 0; y < half_rows; ++y) {
                show_kept_row(half, y, {0, width});
            }
        }
    }

    void show_drawn() {
        std::swap(drawn_, shown_);
        pictures_held_ = 0;
        has_waiting_ = false;
    }

    const uint32_t* pixels() const { return shown_.data(); } // what the window shows
    const uint32_t* drawn() const { return drawn_.data(); }  // before finish(): what the DS shows
    Kept& kept() { return *kept_; }

private:
    // Another memory bank than the one the capture writes to belongs to the textures: the DS reads black there.
    static bool reads_kept_half(const Registers& now) {
        const uint32_t read_bank = (now.main.display >> 18) & 3u, written_bank = (now.capture >> 16) & 3u;
        return read_bank == written_bank;
    }

    // A half is as new as the capture it comes from. The main engine shows the picture it draws, or what the last capture
    // of this half has left in memory.
    void count_captures(const Registers& now, int main_half) {
        const std::array<unsigned, 2> before = kept_->captured_as;
        if (now.capture & capture_runs) {
            kept_->captured_as[static_cast<size_t>(main_half)] = ++kept_->captures;
        }
        const std::array<unsigned, 2>& seen = shows_memory(now) ? before : kept_->captured_as;
        is_same_step_ = seen[0] > seen[1];
    }

    static bool shows_memory(const Registers& now) {
        constexpr uint32_t memory_mode = 2; // DISPCNT, display mode: the kept picture, as it was before this capture
        return ((now.main.display >> 16) & 3u) == memory_mode;
    }

    uint32_t* drawn_row(int half, int y) {
        return drawn_.data() + static_cast<size_t>(half * half_rows + y) * width;
    }
    uint16_t* kept_row(int half, int y) {
        return kept_->halves[static_cast<size_t>(half)].data() + static_cast<size_t>(y) * width;
    }

    void prepare_fades(const Registers& now) {
        constexpr uint32_t sprites_on = 1u << 12; // the game shows the kept upper half as sprites, the lower as BG2
        constexpr unsigned background_0_bit = 1u << 0, background_2_bit = 1u << 2, sprite_bit = 1u << 4;
        main_layer_fade_ = layer_fade(now.main, background_0_bit); // the 3D picture is BG0
        main_screen_fade_ = screen_fade(now.main);
        kept_layer_fade_ = layer_fade(now.sub, now.sub.display & sprites_on ? sprite_bit : background_2_bit);
        kept_screen_fade_ = screen_fade(now.sub);
    }

    void show_kept_row(int half, int y, Columns columns) {
        const Fade layer = kept_layer_fade_, screen = kept_screen_fade_;
        const uint16_t* kept = kept_row(half, y);
        uint32_t* drawn = drawn_row(half, y);
        for_columns(columns, [=](int x) { drawn[x] = to_window(screen(layer(from_kept(kept[x])))); });
    }

    // `wide`: the new picture's row.
    void add_main_row(const Registers& now, int half, int y, const uint32_t* wide, Columns columns) {
        const Fade layer = main_layer_fade_, screen = main_screen_fade_;
        const uint32_t has_kept = reads_kept_half(now) ? 0xffffu : 0; // the kept colour, or black
        uint16_t* kept = kept_row(half, y);
        uint32_t* drawn = drawn_row(half, y);
        if (shows_memory(now)) {
            for_columns(columns, [=](int x) { drawn[x] = to_window(screen(from_kept(kept[x] & has_kept))); });
        } else {
            for_columns(columns, [=](int x) { drawn[x] = to_window(screen(layer(from_drawn(wide[x])))); });
        }
        if (now.capture & capture_runs) {
            const Mix mix(now.capture);
            for_columns(columns, [=](int x) {
                kept[x] = mix(layer(from_drawn(wide[x])), from_kept(kept[x] & has_kept));
            });
        }
    }

    std::vector<uint32_t> drawn_, shown_;
    std::vector<uint32_t> waiting_; // a pair with a break in the middle, until the next picture is there to compare
    bool has_waiting_ = false;
    double waiting_step_ = 0;
    std::unique_ptr<Kept> kept_ = std::make_unique<Kept>();
    bool is_same_step_ = false;
    int pictures_held_ = 0;
    Fade main_layer_fade_, main_screen_fade_, kept_layer_fade_, kept_screen_fade_;
};

} // namespace two_screen_scene
