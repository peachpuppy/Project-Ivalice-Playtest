// A word drawn as one wide picture is no band (dev_ui_word_picture.hpp). Authored texels only, no game data.
#include "dev_ui_word_picture.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr int width = 256;
constexpr int rows = 32;
constexpr int a3i5_alpha = 5;
constexpr uint8_t opaque = 0xe3;
constexpr uint8_t colour_without_opacity = 0x1f;

std::vector<uint8_t> picture(int first_column, int last_column) {
    std::vector<uint8_t> texels(static_cast<size_t>(width * rows), colour_without_opacity);
    for (int y = 0; y < rows; ++y) {
        for (int x = first_column; x <= last_column; ++x) {
            texels[static_cast<size_t>(y * width + x)] = opaque;
        }
    }
    return texels;
}

bool empty_ends(const std::vector<uint8_t>& texels) {
    return dev_ui::has_empty_ends(texels.data(), width, rows, a3i5_alpha);
}

} // namespace

int main() {
    CHECK(empty_ends(picture(60, 190)));     // a word in the middle
    CHECK(!empty_ends(picture(0, 255)));     // a band
    CHECK(!empty_ends(picture(0, 200)));     // a band that ends early on one side
    CHECK(!empty_ends(picture(60, 254)));

    std::vector<uint8_t> one_line = picture(60, 190); // a band with a single stripe
    one_line[static_cast<size_t>(20 * width)] = opaque;
    CHECK(!empty_ends(one_line));

    CHECK(!dev_ui::has_empty_ends(one_line.data(), 4, rows, a3i5_alpha)); // too narrow to say
    std::puts("dev_ui_word_picture: PASS");
    return 0;
}
