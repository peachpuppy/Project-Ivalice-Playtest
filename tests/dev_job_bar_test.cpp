// The bar at the job's name (runtime/dev_job_bar.hpp), read from authored pictures of the upper DS screen.
#include "dev_job_bar.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {

using namespace viewer_job_bar;

std::vector<uint32_t> page_with_bar(int filled) {
    std::vector<uint32_t> upper(256 * 192, 0x0082a2);
    for (int y = first_row; y < first_row + rows; ++y) {
        for (int i = 0; i < columns; ++i) {
            upper[static_cast<size_t>(y * 256 + first_column + i)] =
                i < filled ? colour_before_end(filled - 1 - i) : empty;
        }
    }
    return upper;
}

uint32_t& pixel_at(std::vector<uint32_t>& upper, int column, int row) {
    return upper[static_cast<size_t>((first_row + row) * 256 + first_column + column)];
}

void test_every_length() {
    for (int filled = 0; filled <= columns; ++filled) {
        const int read_back = read(page_with_bar(filled).data());
        CHECK(read_back == filled || (filled >= columns - 2 && read_back == columns));
    }
}

void test_letters_lie_over_the_bar() {
    auto upper = page_with_bar(24);
    pixel_at(upper, 23, 0) = 0xcbe3db; // the lower end of a letter at the bar's last column
    pixel_at(upper, 23, 1) = 0x182038;
    pixel_at(upper, 50, 0) = 0xcbe3db;
    CHECK(read(upper.data()) == 24);
}

void test_an_unsure_picture_gives_no_value() {
    CHECK(read(nullptr) == -1);
    const std::vector<uint32_t> other_page(256 * 192, 0x0082a2);
    CHECK(read(other_page.data()) == -1);

    auto fading = page_with_bar(24);
    for (uint32_t& pixel : fading) {
        pixel = pixel >> 1 & 0x7f7f7f;
    }
    CHECK(read(fading.data()) == -1);

    auto covered = page_with_bar(24);
    pixel_at(covered, 80, 1) = 0x257b84; // the edge of a window that slides over the page
    CHECK(read(covered.data()) == -1);
}

void test_the_drawn_bar() {
    std::vector<uint32_t> canvas(384 * 216, 0);
    const auto row = canvas.begin() + 10 * 384 + 20;
    draw(canvas, 20, 10, 40, columns);
    CHECK(row[39] == 0xe35920 && row[0] != edge && row[40] == 0);
    draw(canvas, 20, 10, 40, 1); // a little is still seen
    CHECK(row[0] == 0xe35920 && row[1] == edge);
    draw(canvas, 20, 10, 40, 0);
    CHECK(row[0] == edge);
}

} // namespace

int main() {
    test_every_length();
    test_letters_lie_over_the_bar();
    test_an_unsure_picture_gives_no_value();
    test_the_drawn_bar();
    std::printf("dev job bar: all checks passed\n");
    return 0;
}
