// Places outside of a picture: nothing is written there, black is read, and what is inside stays right.
#include "dev_picture_limits.hpp"
#include <algorithm>
#include <climits>
#include <cstdio>
#include <utility>
#include <vector>

namespace {
constexpr int width = 20, height = 10;
constexpr uint32_t ink = 0x123456, untouched = 0xffffff, guard = 0xabcdef;
int failures = 0;

void check(bool is_right, const char* what) {
    if (!is_right) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

// A canvas inside of a larger list, so that a write beside it is seen.
struct GuardedCanvas {
    static constexpr int around = 1000;
    std::vector<uint32_t> memory = std::vector<uint32_t>(2 * around + width * height, guard);
    GuardedCanvas() { std::fill_n(data(), size(), untouched); }
    uint32_t* data() { return memory.data() + around; }
    size_t size() const { return static_cast<size_t>(width) * height; }
    uint32_t& operator[](size_t index) { return data()[index]; }
    int count(uint32_t colour) const { return static_cast<int>(std::count(memory.begin(), memory.end(), colour)); }
    bool is_guard_whole() const { return count(guard) == 2 * around; }
};

void rows_are_cut_at_the_edges() {
    struct Case { int x, y, count, drawn; };
    constexpr Case cases[] = {{2, 3, 5, 5}, {-3, 0, 5, 2}, {18, 9, 5, 2}, {-5, 4, 100, width}, {0, -1, 5, 0},
                              {0, height, 5, 0}, {width, 2, 5, 0}, {-5, 2, 5, 0}, {4, 4, 0, 0}, {4, 4, -3, 0},
                              {INT_MAX, 2, INT_MAX, 0}, {INT_MIN, 2, INT_MAX, 0}, {3, INT_MAX, 4, 0}};
    for (const Case& now : cases) {
        GuardedCanvas canvas;
        picture_limits::fill_row(canvas, width, height, now.x, now.y, now.count, ink);
        check(canvas.count(ink) == now.drawn && canvas.is_guard_whole(), "a filled row");
    }
}

void copies_keep_their_columns() {
    std::vector<uint32_t> screen(256 * 192);
    for (size_t i = 0; i < screen.size(); ++i) {
        screen[i] = static_cast<uint32_t>(i);
    }
    GuardedCanvas canvas;
    picture_limits::copy_ds_row(screen.data(), -2, 1, canvas, width, height, 5, 6, 6);
    check(canvas[6 * width + 6] == untouched && canvas[6 * width + 7] == 256, "columns left of the screen are left out");
    picture_limits::copy_ds_row(screen.data(), 250, 191, canvas, width, height, -1, 7, 30);
    check(canvas[7 * width] == 191 * 256 + 251 && canvas[7 * width + 4] == 191 * 256 + 255 &&
          canvas[7 * width + 5] == untouched, "both edges at once");
    picture_limits::copy_ds_row(screen.data(), 0, 192, canvas, width, height, 0, 8, 9);
    picture_limits::copy_ds_row(screen.data(), 0, -1, canvas, width, height, 0, 8, 9);
    picture_limits::copy_ds_row(nullptr, 0, 0, canvas, width, height, 0, 8, 9);
    check(canvas[8 * width] == untouched && canvas.is_guard_whole(), "no row outside of the screen");
}

void single_pixels() {
    std::vector<uint32_t> screen(256 * 192, 0xff000000u | ink);
    check(picture_limits::ds_pixel(screen.data(), 255, 191) == ink, "the last pixel of a screen");
    for (const auto& [x, y] : {std::pair{-1, 0}, {256, 0}, {0, -1}, {0, 192}, {INT_MAX, INT_MAX}, {INT_MIN, INT_MIN}}) {
        check(picture_limits::ds_pixel(screen.data(), x, y) == 0, "black outside");
    }
    check(picture_limits::ds_pixel(nullptr, 0, 0) == 0, "no screen");
    GuardedCanvas canvas;
    picture_limits::set_pixel(canvas, width, height, width, 0, ink);
    picture_limits::set_pixel(canvas, width, height, 0, height, ink);
    picture_limits::set_pixel(canvas, width, height, -1, -1, ink);
    picture_limits::set_pixel(canvas, width, height, width - 1, height - 1, ink);
    check(canvas.count(ink) == 1 && canvas.is_guard_whole(), "one pixel inside");
}

void an_empty_canvas_takes_nothing() {
    std::vector<uint32_t> empty;
    picture_limits::fill_row(empty, width, height, 0, 0, 5, ink);
    picture_limits::set_pixel(empty, width, height, 0, 0, ink);
    check(empty.empty(), "an empty canvas");
}
} // namespace

int main() {
    rows_are_cut_at_the_edges();
    copies_keep_their_columns();
    single_pixels();
    an_empty_canvas_takes_nothing();
    std::puts(failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
