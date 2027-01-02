// SPDX-License-Identifier: GPL-3.0-or-later
// Authored moving geometry. The 2D picture is complete at the VBlank callback.
// The window must still see that picture after the next polygon list is installed.
#include "dev_geometry.h"
#include "dev_video.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" const uint8_t* dev_terrain_memory(uint32_t, unsigned) {
    return nullptr;
}

extern "C" void dev_fail(const char* reason) {
    std::fprintf(stderr, "fine motion frame %llu: %s\n", static_cast<unsigned long long>(dev_video_frames()), reason);
    std::exit(1);
}

namespace {
constexpr std::array shifts{-1307, -1307, -991, -603, -269, 23, 383, 771, 1107, 1441, 1441, 1441};
constexpr unsigned rows = 192;
constexpr unsigned lines_per_frame = 263;
constexpr unsigned ticks_per_line = 2130;
unsigned columns;
unsigned scale;
unsigned moves;
bool resolved_edge;
std::vector<uint32_t> reference_lower;
std::vector<uint32_t> reference_fine;
std::array<uint64_t, shifts.size()> reference_hash{};

void require(bool condition, const char* reason) {
    if (!condition) dev_fail(reason);
}

void command(uint32_t op, uint32_t value = 0) {
    dev_geometry_write(0x04000400 + 4 * op, value, 4);
}

void setup() {
    dev_video_reset();
    dev_video_write(0, 0x04000304, 0x020f, 2); // 3D picture on the lower screen.
    for (unsigned mode : {0u, 2u, 3u}) {
        command(0x10, mode);
        command(0x15); // Identity matrix.
    }
    dev_geometry_write(0x04000350, 0, 4);
    dev_geometry_write(0x04000354, 0x7fff, 4);
    command(0x60, 0xbfff0000);
    dev_video_write(0, 0x05000000, 0x03e0, 2);
    dev_video_write(0, 0x04000000, 0x10108, 4);
}

void triangle(int shift) {
    command(0x29, 0x001f00c0);
    command(0x2a, 0);
    command(0x20, 0x1f); // Solid red on green.
    command(0x40);
    const auto vertex = [shift](int x, int y) {
        command(0x23, (uint32_t(uint16_t(y)) << 16) | uint16_t(x + shift));
        command(0x23, 0);
    };
    vertex(-2048, -2048);
    vertex(2048, -2048);
    vertex(0, 2048);
    command(0x41);
    command(0x50); // Swap on the next VBlank.
}

const uint32_t* lower_screen() {
    unsigned width = 0;
    const auto* picture = dev_video_window_wide(&width);
    require(picture && width == columns, "unexpected lower screen width");
    return width == 256 ? dev_video_presented_screen(1) : picture;
}

void before_swap() {
    if (dev_video_frames() == 1) return;
    const auto* lower = lower_screen();
    if (!reference_lower.empty() && !std::equal(reference_lower.begin(), reference_lower.end(), lower)) ++moves;
    reference_lower.assign(lower, lower + columns * rows);
    unsigned w = 0, h = 0;
    const auto* fine = dev_video_presented_scaled(lower, columns, &w, &h);
    if (scale == 1) {
        require(!fine, "unexpected 1x raster");
        return;
    }
    require(fine && w == columns * scale && h == rows * scale, "invalid reference raster");
    reference_fine.assign(fine, fine + w * h);
    // Require detail inside a native pixel. A doubled native image could otherwise pass.
    for (unsigned y = 0; y < h && !resolved_edge; ++y) {
        const auto* row = fine + y * w;
        for (unsigned x = 0; x < w; x += scale) {
            if (row[x] != row[x + scale - 1]) {
                resolved_edge = true;
                break;
            }
        }
    }
}

void run(bool with_reference) {
    setup();
    if (with_reference) dev_video_set_vblank_callback(before_swap);
    for (unsigned i = 0; i < shifts.size(); ++i) {
        triangle(shifts[i]);
        dev_video_time(uint64_t(ticks_per_line) * (i * lines_per_frame + rows));
        require(dev_video_frames() == i + 1, "missed frame boundary");
        const auto* lower = lower_screen();
        unsigned w = 0, h = 0;
        const auto* fine = scale > 1 ? dev_video_window_scaled(lower, columns, &w, &h) : nullptr;
        // The first picture has no list before it. Its request has the third one prepared: the second has begun already.
        // Until then the window shows the DS-sized picture, not a sharp one of the wrong moment.
        if (i < 2) {
            require(!fine, "sharp picture from the next picture's pieces");
            continue;
        }
        if (scale > 1) require(fine && w == columns * scale && h == rows * scale, "invalid live raster");
        if (with_reference) {
            require(std::equal(reference_lower.begin(), reference_lower.end(), lower), "native picture changed");
            if (fine) require(std::equal(reference_fine.begin(), reference_fine.end(), fine), "wrong live fine picture");
        }
        // Repeat without the reference draw to catch any observer effect.
        uint64_t hash = 14695981039346656037ull;
        const auto add = [&hash](uint32_t pixel) { hash = (hash ^ pixel) * 1099511628211ull; };
        std::for_each_n(lower, columns * rows, add);
        if (fine) {
            std::for_each_n(fine, w * h, add);
        }
        if (with_reference) {
            reference_hash[i] = hash;
        } else {
            require(reference_hash[i] == hash, "reference draw changed the result");
        }
    }
    dev_video_shutdown();
}
} // namespace

int main() {
    require(dev_geometry_enabled(), "software 3D is required");
    const char* wide = std::getenv("IVALICE_DEV_WIDE");
    require(wide && (wide[0] == '0' || wide[0] == '1') && !wide[1], "missing CTest width");
    columns = wide[0] == '1' ? 342 : 256;
    scale = dev_video_render_scale();
    run(true);
    require(moves == 8, "fixture did not move on all eight steps");
    require(scale == 1 || resolved_edge, "no subpixel detail");
    run(false);
    std::printf("FINE_MOTION_PASS scale=%u width=%u moves=%u still=3 observer=matched\n", scale, columns, moves);
}
