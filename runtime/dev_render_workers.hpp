// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string_view>

namespace dev_render_scale {

// Includes the calling thread. Only the 684 x 384 Windows picture has been timed with four workers.
constexpr unsigned drawing_workers(unsigned scale, unsigned width, unsigned processors, bool windows,
                                   std::string_view setting) {
    if (scale <= 1) return 1;
    if (setting == "1") return 1;
    if (setting == "2") return 2;
    if (setting == "3") return 3;
    if (setting == "4") return 4;
    if (!setting.empty()) return 2;
    if (windows && scale == 2 && width == 342 && processors >= 16) return 4;
    return processors >= 4 ? 3 : 2;
}

// Two columns, two full rows and a final strip. Give each full tile the same number of pixels.
// Keep the old split if a worker failed to start or the caller asked for a particular tile size.
constexpr int column_width(int requested, bool custom, int picture, int height, unsigned workers) {
    return !custom && workers == 4 && picture == 684 && height == 384 ? picture / 2 : requested;
}

// The field under a page of ours is DS-sized and drawn beside the game's own picture, which has two threads already.
constexpr unsigned field_workers(unsigned processors, std::string_view setting) {
    if (setting == "1") return 1;
    if (setting == "2") return 2;
    return processors >= 12 ? 3 : processors >= 8 ? 2 : 1;
}

// A DS-sized picture for several threads is cut into strips. Two for each of them: the sky and the map do not cost the
// same, and who is ready first takes the next. They also let an outdated picture end soon.
constexpr int row_count(int largest, int height, unsigned workers) {
    return workers > 1 && height == 192 ? height / static_cast<int>(workers * 2) : largest;
}

} // namespace dev_render_scale
