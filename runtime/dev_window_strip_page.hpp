#pragma once
/* The DS upper screen's page in a battle: its background, and the red bar at the top with the objective and the law
 * under it. */
#include <cstdint>
#include "dev_window_cutout.hpp"

namespace viewer_strip {

// The page is cream with a darker border and a ring: circles around the point (127.5, 156).
constexpr uint32_t k_cream = 0xebd38a;
constexpr uint32_t k_sand = 0xebc369;
constexpr uint32_t k_ring = 0xeba210;
// After a broken law the whole page is teal and without the Judge. The circles and the border are the same, in two
// colours only. The lower border may run through the circles, so either colour can be the page there.
constexpr uint32_t k_teal = 0x206971;
constexpr uint32_t k_teal_ring = 0x208282;

struct Ground {
    uint32_t rgb = 0;
    bool edge = false; // within a pixel and a half of a circle, where the colours are blended
};

// The empty page at one place. All lengths are doubled, because the middle of the circles lies between two columns.
inline Ground ground(int x, int y, bool teal = false) {
    struct Circle {
        int radius;
        uint32_t inside;
    };

    constexpr Circle circles[] = {{127, k_sand}, {103, k_cream}, {95, k_ring}, {71, k_cream}, {63, k_ring}};
    constexpr int blended = 3;
    const int dx = 2 * x - 255;
    const int dy = 2 * y - 312;
    const int distance_squared = dx * dx + dy * dy;
    const auto is_within = [distance_squared](int radius) { return distance_squared <= radius * radius; };
    const bool is_border = y >= 188 || x < 4 || x >= 252;
    Ground found{is_border ? k_sand : k_cream, false};
    for (const Circle& circle : circles) {
        if (!is_within(circle.radius + blended)) {
            break; // the next ones are smaller
        }
        if (is_within(circle.radius)) {
            found.rgb = circle.inside;
        }
        const int inner = circle.radius - blended;
        found.edge |= distance_squared >= inner * inner;
    }
    if (teal) {
        const bool is_in_ring = is_within(circles[0].radius);
        found.edge |= is_in_ring && y >= 188;
        found.rgb = found.rgb == k_ring || (found.rgb == k_sand && !is_in_ring) ? k_teal_ring : k_teal;
    }
    return found;
}

inline bool is_ground(uint32_t rgb, int x, int y, bool teal = false) {
    const Ground page = ground(x, y, teal);
    if (near_rgb(rgb, page.rgb, 3)) {
        return true;
    }
    if (!page.edge) {
        return false;
    }
    if (teal) {
        return is_one_of(rgb, {k_teal, k_teal_ring, 0x207179u, 0x207971u}, 3);
    }
    // All colours on the edges of the circles, measured on an empty ring.
    return is_one_of(rgb, {k_cream, k_sand, k_ring, 0xebb241u, 0xebc361u, 0xebd382u, 0xebcb71u, 0xebcb79u, 0xebaa28u},
                     3);
}

constexpr uint32_t k_label = 0xba5951; // the words over the law

struct Header {
    Bits objective;
    Bits mark; // the crossed sign beside the law
    Bits label;
    Bits law;
    bool ok = false; // the red bar and the page under it are at full colour

    bool operator==(const Header& other) const {
        return ok == other.ok && objective == other.objective && mark == other.mark && label == other.label &&
               law == other.law;
    }
};

// Whether the battle page is there at full colour. The bar is tested in row 0, because a tall accent reaches row 1.
inline bool page_ready(const uint32_t* screen) {
    constexpr uint32_t bar = 0xb23028;
    return screen && near_rgb(at(screen, 60, 0), bar) && near_rgb(at(screen, 200, 0), bar) &&
           near_rgb(at(screen, 128, 20), k_cream) && near_rgb(at(screen, 20, 40), 0x928241);
}

inline Header read_header(const uint32_t* screen) {
    Header header;
    header.ok = page_ready(screen);
    if (!header.ok) {
        return header;
    }
    const auto is_label = [](uint32_t rgb) { return near_rgb(rgb, k_label, 4); };
    header.objective = cut(screen, 30, 0, screen_w, 16, [](uint32_t rgb, int, int) {
        return !is_one_of(rgb, {0xb23028u, 0x822818u, 0x922818u, 0xa23020u}, 4);
    });
    header.label = cut(screen, 24, 18, 112, 25, [&](uint32_t rgb, int, int) { return is_label(rgb); });
    if (header.label.empty()) {
        return header; // a battle without a law
    }
    header.mark = cut(screen, 18, 24, 37, 42, [](uint32_t rgb, int, int) {
        return is_one_of(rgb, {0xf3d382u, 0xb29a59u, 0xcbb269u, 0x928241u}, 4);
    });
    header.law = cut(screen, 38, 25, 214, 40, [&](uint32_t rgb, int, int y) {
        const bool is_paper = is_one_of(rgb, {0xdbc371u, 0xcbaa59u, k_cream}, 4);
        return !is_paper && !(y < 26 && is_label(rgb));
    });
    return header;
}

} // namespace viewer_strip
