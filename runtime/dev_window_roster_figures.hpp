#pragma once
/* The figures of the placement card (dev_window_roster.hpp) from one picture to the next.
 *
 * On the DS the unit in the ring grows and shrinks; on the card it stays small. On the DS a badge or another figure can
 * cover a part of a figure; on the card it stays whole. So we remember every figure at its small size, find it again in
 * the next picture and show the remembered one wherever the DS shows less. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>
#include "dev_window_strip.hpp"

namespace viewer_roster {

using viewer_strip::Bits;

// The places of the DS strip: the columns in which the middle of a resting figure stands. The first and the last one
// lie beside the screen.
constexpr int ds_ring = 128;
constexpr std::array<int, 9> ds_slot{-13, 17, 47, 77, ds_ring, 179, 209, 239, 269};

// `center2` is twice a DS column, as in viewer_strip::Unit.
inline bool is_in_ring(int center2) {
    return std::abs(center2 - 2 * ds_ring) <= 28;
}

class RosterFigures {
public:
    using Unit = viewer_strip::Unit;

    void reset() {
        known.clear();
        full_size_frames = 0;
    }

    // Replaces the figures of a DS picture by those that the card shows. Returns whether one of them is on its way.
    bool follow(std::vector<Unit>& units) {
        shown.clear();
        next.clear();
        has_moved = false;
        has_full_size = false;
        for (Unit& unit : units) {
            take(unit);
        }
        full_size_frames = has_full_size ? full_size_frames + 1 : 0;
        units = std::move(shown);
        known = std::move(next);
        return has_moved;
    }

private:
    // How far the remembered picture of a figure can be trusted.
    enum class Trust {
        sure,        // we saw the same free picture twice
        seen_once,   // free of the screen's edge, but its neighbour may have covered or touched it
        cut_by_edge, // never seen without the edge
    };

    // All columns are doubled.
    struct Known {
        int center = 0;
        int speed = 0; // columns in the last picture, 0 if it rests
        Bits px;
        Trust trust = Trust::sure;
        bool is_found = false; // in the new picture
    };

    // Where a figure stands in the new picture. The edges are doubled columns.
    struct Place {
        int left;
        int right;
        bool in_ring;
        bool cut_off; // by the edge of the screen

        int width() const { return (right - left) / 2; }

        // Too wide for one figure.
        bool is_wide() const { return width() >= 34; }

        // The rows that a small figure can have.
        int most_rows() const { return in_ring ? 36 : 46; }
    };

    static constexpr int foot = 181;     // the row under every small figure
    static constexpr int resting = 5;    // the farthest that a resting figure sways
    static constexpr int other_pose = 3; // rows by which another pose of the same figure can be higher

    std::vector<Known> known;
    int full_size_frames = 0; // for how many pictures the ring's unit has been drawn doubled

    // For the picture that is being read.
    std::vector<Unit> shown;
    std::vector<Known> next;
    bool has_moved = false;
    bool has_full_size = false;

    static Place place_of(const Unit& unit) {
        const int columns = unit.big ? 2 * unit.px.w : unit.px.w;
        return {2 * unit.px.x, 2 * (unit.px.x + columns), is_in_ring(unit.center),
                unit.px.x == 0 || unit.px.x + unit.px.w >= viewer_strip::screen_w};
    }

    static int count_pixels(const Bits& picture) {
        return static_cast<int>(
            std::count_if(picture.px.begin(), picture.px.end(), [](uint32_t pixel) { return pixel != 0; }));
    }

    // Whether `picture` shows the unit of `whole` in any size or pose, or a part of it: four of five pixels have a
    // colour of that figure. The outline does not count, because every figure has it.
    static bool is_alike(const Bits& picture, const Bits& whole) {
        constexpr uint32_t outline = 0x101008;
        std::vector<uint32_t> colours(whole.px);
        std::sort(colours.begin(), colours.end());
        int pixels = 0;
        int equal = 0;
        for (uint32_t pixel : picture.px) {
            if (pixel && (pixel & 0xffffff) != outline) {
                ++pixels;
                equal += std::binary_search(colours.begin(), colours.end(), pixel);
            }
        }
        return equal * 5 >= pixels * 4;
    }

    static int distance(const Unit& unit, const Known& figure) {
        return std::min(std::abs(unit.center - figure.center), std::abs(unit.center - figure.center - figure.speed));
    }

    void take(Unit& unit) {
        const Place place = place_of(unit);
        if (place.is_wide() && !unit.big) {
            const std::vector<Known*> joined = find_joined(unit, place);
            if (joined.size() >= 2) {
                show_joined(joined, place);
                return;
            }
        }
        if (Known* figure = find_known(unit, place)) {
            show_again(*figure, unit, place);
        } else {
            show_new(unit, place);
        }
    }

    // The remembered figures that have run together into this one on the DS, from left to right: all whose expected
    // place lies inside. The unit that leaves the ring runs faster than the row, and only its colours tell it.
    std::vector<Known*> find_joined(const Unit& unit, const Place& place) {
        std::vector<Known*> joined;
        for (Known& figure : known) {
            const int expected = figure.center + figure.speed;
            if (!figure.is_found && expected >= place.left && expected <= place.right) {
                joined.push_back(&figure);
            }
        }
        if (joined.size() >= 2) {
            return joined;
        }
        constexpr int farthest = 120;
        std::vector<Known*> alike;
        for (Known& figure : known) {
            const bool is_new = std::find(joined.begin(), joined.end(), &figure) == joined.end();
            if (!figure.is_found && is_new && std::abs(unit.center - figure.center) <= farthest &&
                is_alike(figure.px, unit.px)) {
                alike.push_back(&figure);
            }
        }
        std::sort(alike.begin(), alike.end(), [&](const Known* a, const Known* b) {
            return std::abs(unit.center - a->center) < std::abs(unit.center - b->center);
        });
        for (size_t i = 0; i < alike.size() && joined.size() < 2; ++i) {
            joined.push_back(alike[i]);
        }
        std::sort(joined.begin(), joined.end(), [](const Known* a, const Known* b) { return a->center < b->center; });
        return joined;
    }

    // Every one of them stands at its own place again. They keep the order that they have on the DS.
    void show_joined(const std::vector<Known*>& joined, const Place& place) {
        bool is_first = true;
        for (Known* figure : joined) {
            const int width = figure->px.w;
            const int center = is_first ? place.left + width
                                        : std::max(std::min(figure->center + figure->speed, place.right - width),
                                                   next.back().center + width);
            is_first = false;
            figure->is_found = true;
            show_remembered(*figure, center, center - figure->center, figure->trust);
        }
        has_moved = true;
    }

    template <class Condition>
    Known* find_nearest(const Unit& unit, int farthest, Condition&& is_possible) {
        Known* nearest = nullptr;
        int best = farthest + 1;
        for (Known& figure : known) {
            const int far_off = distance(unit, figure);
            if (!figure.is_found && far_off < best && is_possible(figure)) {
                best = far_off;
                nearest = &figure;
            }
        }
        return nearest;
    }

    // The remembered figure that this one is, or nullptr for a new one. A scroll goes a whole place in a few pictures,
    // so the nearest place may have been another unit's. The one that leaves the ring is faster still: up to 40 columns
    // in a picture.
    Known* find_known(const Unit& unit, const Place& place) {
        Known* nearest = find_nearest(unit, 32, [](const Known&) { return true; });
        if (nearest && is_alike(unit.px, nearest->px)) {
            return nearest;
        }
        if (Known* own = find_nearest(unit, 120, [&](const Known& it) { return is_alike(unit.px, it.px); })) {
            return own;
        }
        const bool is_free = !place.in_ring && !unit.hidden && !place.cut_off;
        return is_free ? nullptr : nearest;
    }

    void show_new(Unit& unit, const Place& place) {
        if (unit.big) {
            has_full_size |= place.in_ring;
        } else if (unit.px.h > place.most_rows()) {
            return; // half grown, and never seen small: we cannot draw it
        }
        const Trust trust = place.cut_off ? Trust::cut_by_edge : unit.big ? Trust::sure : Trust::seen_once;
        next.push_back({unit.center, 0, unit.px, trust});
        shown.push_back(std::move(unit));
    }

    void show_remembered(const Known& figure, int center, int speed, Trust trust) {
        Unit unit;
        unit.px = figure.px;
        unit.px.x = (center - unit.px.w) / 2;
        unit.px.y = foot - unit.px.h;
        unit.center = center;
        next.push_back({center, speed, figure.px, trust});
        shown.push_back(std::move(unit));
    }

    // Whether the DS shows the figure at least as well as we remember it. (A first picture is judged by
    // improves_first.)
    bool is_good_picture(const Known& figure, const Unit& unit, const Place& place, bool is_whole) const {
        if (unit.big) {
            return full_size_frames >= 1; // the last picture in which it grows can look doubled already
        }
        if (is_whole && !(unit.hidden && place.in_ring)) {
            return true;
        }
        if (place.cut_off) {
            return count_pixels(unit.px) > count_pixels(figure.px);
        }
        return !place.in_ring && !unit.hidden && unit.px.h <= figure.px.h + other_pose &&
               std::abs(unit.center - figure.center) <= 2;
    }

    // Whether this is a better picture of a figure that we have not seen whole for sure. It is taken as soon as the
    // figure stands free, not only when it rests.
    static bool improves_first(const Known& figure, const Unit& unit, const Place& place) {
        if (figure.trust == Trust::sure || place.cut_off || unit.big || unit.hidden || place.is_wide()) {
            return false;
        }
        return unit.px.h <= (figure.trust == Trust::seen_once ? figure.px.h + other_pose : place.most_rows());
    }

    void show_again(Known& figure, Unit& unit, const Place& place) {
        figure.is_found = true;
        has_full_size |= unit.big;
        const int shift = unit.center - figure.center;
        const int speed = std::abs(shift) > resting ? shift : 0;
        has_moved |= speed != 0;

        const int pixels = count_pixels(unit.px);
        const int pixels_before = count_pixels(figure.px);
        const bool is_whole = pixels * 10 >= pixels_before * 9 && pixels * 10 <= pixels_before * 11 &&
                              unit.px.h <= figure.px.h + other_pose;
        bool is_good = is_good_picture(figure, unit, place, is_whole);
        Trust trust = figure.trust;
        if (improves_first(figure, unit, place)) {
            is_good = true;
            trust = trust == Trust::seen_once && is_whole ? Trust::sure : Trust::seen_once;
        } else if (place.cut_off && is_good) {
            trust = Trust::cut_by_edge;
        }
        if (is_good) {
            next.push_back({unit.center, speed, unit.px, trust});
            shown.push_back(std::move(unit));
        } else {
            show_remembered(figure, center_behind(figure, unit, place, trust), speed, trust);
        }
    }

    // Where the remembered figure stands if the DS shows only a part of it, or more than it.
    static int center_behind(const Known& figure, const Unit& unit, const Place& place, Trust trust) {
        const int width = figure.px.w;
        if (place.cut_off) {
            const bool is_left_edge = unit.px.x == 0;
            return is_left_edge ? 2 * (unit.px.x + unit.px.w) - width : 2 * unit.px.x + width;
        }
        // It has run together with one that we have not seen before. (The big one that leaves the ring is higher.)
        if (place.is_wide() && trust != Trust::cut_by_edge && width + 8 <= place.width() &&
            unit.px.h <= figure.px.h + other_pose) {
            return std::clamp(figure.center + figure.speed, place.left + width, place.right - width);
        }
        return unit.center;
    }
};

} // namespace viewer_roster
