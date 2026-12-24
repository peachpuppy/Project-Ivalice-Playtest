// A summon over both DS screens (runtime/dev_two_screen_scene.hpp): when a picture belongs to one, and what stands
// beside the DS's own columns. The register values are those of the thirteen summons; the pictures are plain colours.
#include "dev_two_screen_scene.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1); \
        } \
    } while (0)

using namespace two_screen_scene;

namespace {

constexpr uint32_t capture_running = 0x80000000u;

// The lower half is drawn while the kept upper half is shown as sprites, and the other way round.
Registers lower_half() {
    Registers now;
    now.main = {0x00091b1d, 0x00bf, 0, 0};
    now.sub = {0x00011035, 0x00bf, 0, 0};
    now.capture = capture_running | 0x40320010;
    now.main_above = false;
    return now;
}
Registers upper_half() {
    Registers now = lower_half();
    now.main.display = 0x000d1b1d;
    now.sub.display = 0x00010435;
    now.capture = capture_running | 0x40330010;
    now.main_above = true;
    return now;
}

void recognises_only_a_scene() {
    for (const bool was_scene : {false, true}) {
        CHECK(is_scene(lower_half(), was_scene));
        CHECK(is_scene(upper_half(), was_scene));
        CHECK(!is_scene(Registers{}, was_scene)); // after a reset
    }

    Registers battle = lower_half(); // the picture before the summon: captured too, but not mixed
    battle.capture = capture_running | 0x01320010;
    battle.sub.display = 0x00011f30;
    CHECK(!is_scene(battle, false));

    Registers after = lower_half(); // the first picture after it: only the other engine has changed
    after.sub.display = 0x00011f30;
    after.capture &= ~capture_running;
    CHECK(!is_scene(after, true));

    Registers late = lower_half(); // the game was late: the same half again, no new capture
    late.capture &= ~capture_running;
    CHECK(is_scene(late, true));
    CHECK(!is_scene(late, false)); // but no scene begins like this

    Registers without_3d = lower_half();
    without_3d.main.display &= ~0x8u;
    CHECK(!is_scene(without_3d, true));
}

// The value of one channel after a fade; the two others have other values and must come out right as well.
unsigned after(const Fade& fade, unsigned value) {
    const uint32_t result = fade(value | (63 - value) << 10 | value << 20);
    CHECK((result & 1023u) == result >> 20);
    return result & 1023u;
}

void fades_like_the_ds() {
    Engine engine;
    engine.blend = 0x00bf;
    engine.fade = 16;
    CHECK(after(layer_fade(engine, 1), 0) == 63);
    engine.blend = 0x00ff;
    CHECK(after(layer_fade(engine, 1), 63) == 0);
    engine.fade = 8;
    CHECK(after(layer_fade(engine, 1), 63) == 32 && after(layer_fade(engine, 1), 1) == 1);
    engine.blend = 0x00fe; // not this layer
    CHECK(after(layer_fade(engine, 1), 63) == 63);
    engine.blend = 0x0148; // the light is mixed in, nothing fades
    CHECK(after(layer_fade(engine, 1), 63) == 63);
    engine.master = 0x4008;
    CHECK(after(screen_fade(engine), 0) == 31);
    engine.master = 0x8008;
    CHECK(after(screen_fade(engine), 63) == 31);
}

// Three channels in one number against the DS's rule for one channel, for every value and every strength.
void whole_colours_follow_the_rule() {
    for (unsigned strength = 0; strength <= 16; ++strength) {
        for (unsigned value = 0; value < 64; ++value) {
            for (const unsigned rounding : {0u, 7u, 8u, 15u}) {
                CHECK(after(brighter(strength, rounding), value) ==
                      value + (((63 - value) * strength + rounding) >> 4));
                CHECK(after(darker(strength, rounding), value) == value - ((value * strength + rounding) >> 4));
            }
        }
    }
    for (unsigned new_part = 0; new_part <= 16; ++new_part) {
        for (unsigned kept_part = 0; kept_part <= 16; ++kept_part) {
            const Mix mix(kept_part << 8 | new_part);
            for (unsigned both = 0; both < 32 * 32; ++both) {
                const unsigned fresh = both % 32, kept = both / 32;
                const unsigned one = std::min(31u, (fresh * new_part + kept * kept_part + 8) >> 4);
                const unsigned other = std::min(31u, (kept * new_part + fresh * kept_part + 8) >> 4);
                CHECK(mix(from_kept(fresh | kept << 5 | fresh << 10), from_kept(kept | fresh << 5 | kept << 10)) ==
                      (one | other << 5 | one << 10));
            }
        }
    }
    CHECK(from_drawn(0x3f0102) == (2u | 1u << 10 | 63u << 20));
    CHECK(to_window(from_drawn(0x3f0120)) == 0x8204ff); // the 3D engine has red in the lowest byte, the window blue
}

uint32_t grey(unsigned six_bits) {
    return six_bits | six_bits << 8 | six_bits << 16;
}

struct Stage {
    std::unique_ptr<Picture> picture = std::make_unique<Picture>();
    std::array<uint32_t, width> row{};

    void add(const Registers& now, unsigned six_bits) {
        row.fill(grey(six_bits));
        picture->add(now, [&](int) { return row.data(); }, both_sides);
    }
    unsigned upper(int x) const { return picture->drawn()[x + 100 * width] & 255u; }
    unsigned lower(int x) const { return picture->drawn()[x + 300 * width] & 255u; }
};

void keeps_and_mixes_both_halves() {
    Stage stage;
    stage.picture->start();
    CHECK(stage.upper(0) == 0 && stage.lower(width - 1) == 0);

    stage.add(lower_half(), 63);
    CHECK(stage.lower(0) == 255 && stage.lower(width - 1) == 255); // shown as it is drawn
    CHECK(stage.upper(0) == 0);                                    // nothing kept of the upper half yet

    stage.add(upper_half(), 40);
    CHECK(stage.lower(0) == 251); // kept with five bits per colour, as on the DS
    CHECK(stage.upper(0) == 162);

    Registers from_memory = lower_half(); // the DS now shows what it kept before, and mixes half of the new picture in
    from_memory.main.display = 0x000a1b1d;
    from_memory.capture = capture_running | 0x40320808;
    stage.add(from_memory, 0);
    CHECK(stage.lower(0) == 251 && stage.upper(0) == 162);
    stage.add(upper_half(), 40);
    CHECK(stage.lower(0) == 130); // half of 31, rounded up

    Registers late = upper_half();
    late.capture &= ~capture_running;
    stage.add(late, 63);
    CHECK(stage.upper(0) == 255); // the new picture is on the screen,
    stage.add(lower_half(), 0);
    CHECK(stage.upper(0) == 162); // but the kept one is still the one before
}

void mixes_black_from_a_bank_of_the_textures() {
    Stage stage;
    stage.picture->start();
    stage.add(lower_half(), 63);
    Registers other_bank = lower_half(); // the first pictures of each summon: half of the new one, and nothing else
    other_bank.main.display = 0x00011b1d;
    other_bank.capture = capture_running | 0x4032080c;
    stage.add(other_bank, 63);
    stage.add(upper_half(), 0);
    CHECK(stage.lower(0) == 186); // twelve sixteenths of 31
}

void starts_black_while_the_3d_picture_is_narrow() {
    Stage stage;
    stage.picture->start();
    stage.picture->add(lower_half(), [](int) -> const uint32_t* { return nullptr; }, both_sides);
    CHECK(stage.lower(0) == 0 && stage.upper(0) == 0);

    Registers white = upper_half(); // the end: both engines fade everything to white
    white.main.fade = white.sub.fade = 16;
    stage.add(white, 20);
    CHECK(stage.upper(0) == 255 && stage.lower(0) == 255);
}

void middle_is_the_ds_picture() {
    Stage stage;
    stage.picture->start();
    stage.add(lower_half(), 63);
    std::vector<uint32_t> upper(ds_width * half_rows, 0x112233), lower(ds_width * half_rows, 0x445566);
    stage.picture->set_middle(upper.data(), lower.data());
    const uint32_t* pixels = stage.picture->drawn();
    CHECK(pixels[side_width] == 0x112233 && pixels[side_width + ds_width - 1] == 0x112233);
    CHECK(pixels[rows * width - side_width - 1] == 0x445566);
    CHECK(pixels[side_width - 1] == 0 && pixels[rows * width - side_width] == 0xffffff);
}

// The same picture twice, once drawn anew and once from memory, as the game changes over in the middle of a summon.
Registers from_memory(Registers now) {
    now.main.display = (now.main.display & ~0x30000u) | 0x20000u;
    return now;
}

struct Shown {
    unsigned upper, lower;
    bool operator==(const Shown&) const = default;
};
Shown show(Stage& stage, const Registers& now, unsigned six_bits) {
    stage.add(now, six_bits);
    stage.picture->finish();
    const uint32_t* pixels = stage.picture->pixels();
    return {pixels[100 * width] & 255u, pixels[300 * width] & 255u};
}

// A fade gives the lower half and the upper half after it one strength. No picture may show two strengths.
void both_halves_change_together() {
    Stage stage;
    stage.picture->start();
    CHECK(show(stage, upper_half(), 0) == (Shown{0, 0}));
    CHECK(show(stage, lower_half(), 20) == (Shown{0, 0})); // waits for its upper half
    const Shown first = show(stage, upper_half(), 20);
    CHECK(first.upper == 81 && first.lower >= 80 && first.lower <= 82);

    Registers late = upper_half(); // the same half once more: nothing new, nothing to wait for
    late.capture &= ~capture_running;
    CHECK(show(stage, late, 20) == first);

    CHECK(show(stage, lower_half(), 40) == first);
    const Shown second = show(stage, upper_half(), 40);
    CHECK(second.upper > first.upper && second.lower > first.lower);

    // From memory each half comes a picture later, so the pictures to show are the ones between.
    const Shown same = show(stage, from_memory(lower_half()), 60);
    CHECK(same.lower == second.lower && same.upper >= second.upper - 2 && same.upper <= second.upper + 2);
    CHECK(show(stage, from_memory(upper_half()), 60) == same);
    const Shown third = show(stage, from_memory(lower_half()), 63);
    CHECK(third.upper > same.upper && third.lower == third.upper);
}

// A flash begins with the upper half: that pair would show a bright upper half over a dark lower one.
void a_flash_reaches_both_halves_in_one_picture() {
    Stage stage;
    stage.picture->start();
    show(stage, lower_half(), 20);
    const Shown before = show(stage, upper_half(), 20);
    show(stage, lower_half(), 20);
    CHECK(show(stage, upper_half(), 60) == before); // waits
    const Shown flash = show(stage, lower_half(), 60);
    CHECK(flash.upper > 200 && flash.lower > 200);
    CHECK(show(stage, upper_half(), 60).lower > 200); // and goes on in its old order
}

// A light in one half only is not a flash that the other half still gets: it may not hold the picture for long.
void a_break_that_stays_is_shown() {
    Stage stage;
    stage.picture->start();
    show(stage, lower_half(), 10);
    CHECK(show(stage, upper_half(), 60).upper == 0);
    CHECK(show(stage, lower_half(), 10).upper > 200);
}

// Halves that never fit, for a long time: no picture waits twice in a row, so the scene moves as often as on the DS.
void a_long_run_of_breaks_keeps_moving() {
    constexpr int pairs = 30, darker_lower_half = 25;
    Stage stage;
    stage.picture->start();
    Shown before = show(stage, lower_half(), 0);
    for (int i = 1; i <= pairs; ++i) { // the upper half gets a little brighter each time
        const auto upper = static_cast<unsigned>(darker_lower_half + i);
        CHECK(show(stage, upper_half(), upper) == before);
        const Shown now = show(stage, lower_half(), static_cast<unsigned>(i));
        CHECK(now.upper > before.upper || i % 2 == 0); // kept halves have five bits: two steps of six bits are one
        CHECK(now.upper >= upper * 4 - 8);
        before = now;
    }
}

void never_stands_still() {
    Stage stage;
    stage.picture->start();
    for (int i = 0; i < 3; ++i) {
        CHECK(show(stage, lower_half(), 63).lower == 0);
    }
    CHECK(show(stage, lower_half(), 63).lower == 255); // the upper half does not come: shown all the same
}

} // namespace

int main() {
    static_assert(side_width * 2 + ds_width == width && width * 9 - rows * 16 < 16, "16:9, the DS in the middle");
    recognises_only_a_scene();
    fades_like_the_ds();
    whole_colours_follow_the_rule();
    keeps_and_mixes_both_halves();
    mixes_black_from_a_bank_of_the_textures();
    starts_black_while_the_3d_picture_is_narrow();
    middle_is_the_ds_picture();
    both_halves_change_together();
    a_flash_reaches_both_halves_in_one_picture();
    a_break_that_stays_is_shown();
    a_long_run_of_breaks_keeps_moving();
    never_stands_still();
    std::printf("two screen scene: ok\n");
    return 0;
}
