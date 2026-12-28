#pragma once

#include "dev_video_resume.hpp"
#include "dev_roster_floor.hpp"
#include "dev_page_under_help.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace viewer_shop { struct IconMemory; }

namespace job_resume {

// The game can replace the unit record before redrawing its equipment. Save the last
// confirmed page alongside the wide edges only for that part of the job change.
using Page = std::array<uint32_t, 18>;
constexpr uint32_t tag = 0x31424f4a; // JOB1
constexpr uint32_t picture_tag = 0x32424f4a; // JOB2, same page followed by the wide picture's center
constexpr uint32_t menu_tag = 0x31554e4d; // MNU1, one roster slot and the full roster background
constexpr uint32_t help_tag = 0x31504c48; // HLP1, also includes the slots behind Equipment Help
constexpr auto covered = page_under_help::drawn_part;
constexpr size_t covered_pixels = covered.columns * covered.rows;
constexpr int unit_view = 1; // exact packed mode without a change to the roster's position
constexpr size_t center_pixels = size_t(video_resume::columns) * video_resume::rows;
constexpr uint32_t last_slot = 32; // one-based index in the clan roster

// The window asks for clean geometry two pictures ahead. Keep the saved background
// under the live controls until the first request made after loading takes effect.
struct MenuBackground {
    static constexpr size_t pixels = roster_floor::width * (roster_floor::above + roster_floor::rows);
    uint64_t frame = 0;
    unsigned width = 0;
    std::vector<uint32_t> scene;
    std::vector<uint32_t> under_help;

    bool ready(uint64_t current, unsigned columns) const {
        return frame && current >= frame && current - frame < 2 && width == columns && scene.size() == pixels;
    }

    bool draw(uint64_t current, unsigned columns, std::vector<uint32_t>& wide) const {
        if (!ready(current, columns) || wide.size() != size_t(columns) * video_resume::rows) return false;
        for (unsigned y = 0; y < video_resume::rows; ++y) {
            const auto* row = scene.data() + (roster_floor::above + y) * roster_floor::width;
            std::copy_n(row, columns, wide.data() + y * columns);
        }
        return true;
    }
};

struct Transition {
    Page page{};
    uint32_t menu_slot = 0;
    bool slot_help = false;
    std::array<uint32_t, 4> help_hint{};
    MenuBackground background;
    uint64_t observed = 0;
    uint64_t loaded = 0;

    // The completed picture and the geometry request made after showing it can differ.
    void record_request(uint64_t frame, int packed_mode) {
        requested = frame && observed == frame && packed_mode == unit_view;
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (!sides.empty() && observed == frame && !menu_slot && page[0]) {
            sides.push_back(tag);
            sides.insert(sides.end(), page.begin(), page.end());
        }
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame, int completed_mode,
                const std::vector<uint32_t>& wide, unsigned width, const uint32_t* floor = nullptr,
                const std::vector<uint32_t>* rows = nullptr) const {
        if (!requested || completed_mode != unit_view || !video_resume::valid_width(width) ||
            wide.size() != size_t(width) * video_resume::rows || sides.size() != video_resume::words(width) ||
            sides[0] != video_resume::tag || sides[1] != width || page[0] > last_slot) {
            append(sides, frame);
            return;
        }
        if (!frame || observed != frame || menu_slot > last_slot || (!menu_slot && !page[0])) return;
        if (menu_slot) {
            if (!floor || width > roster_floor::width) return;
            if (slot_help && (!rows || rows->size() != center_pixels)) return;
            sides.reserve(sides.size() + 2 + MenuBackground::pixels + (slot_help ? covered_pixels + help_hint.size() : 0));
            sides.push_back(slot_help ? help_tag : menu_tag);
            sides.push_back(menu_slot);
            const auto start = sides.size();
            sides.insert(sides.end(), floor, floor + MenuBackground::pixels);
            for (unsigned y = 0; y < video_resume::rows; ++y) {
                auto* row = sides.data() + start + (roster_floor::above + y) * roster_floor::width;
                std::copy_n(wide.data() + y * width, width, row);
            }
            if (slot_help) {
                sides.insert(sides.end(), help_hint.begin(), help_hint.end());
                for (int y = covered.y; y < covered.y + covered.rows; ++y) {
                    const auto row = rows->begin() + y * video_resume::columns + covered.x;
                    sides.insert(sides.end(), row, row + covered.columns);
                }
            }
            return;
        }
        sides.reserve(sides.size() + 1 + page.size() + center_pixels);
        sides.push_back(picture_tag);
        sides.insert(sides.end(), page.begin(), page.end());
        const unsigned margin = (width - video_resume::columns) / 2;
        for (unsigned y = 0; y < video_resume::rows; ++y) {
            const auto start = wide.begin() + y * width + margin;
            sides.insert(sides.end(), start, start + video_resume::columns);
        }
    }

    size_t read(const void* bytes, size_t size, size_t edges, uint64_t frame) {
        *this = {};
        constexpr size_t page_bytes = sizeof(tag) + sizeof(Page);
        constexpr size_t center_bytes = center_pixels * sizeof(uint32_t);
        if (!bytes || !edges || size < edges) return size;
        const size_t extra = size - edges;
        constexpr size_t menu_bytes = sizeof(menu_tag) + sizeof(menu_slot);
        constexpr size_t menu_size = menu_bytes + MenuBackground::pixels * sizeof(uint32_t);
        constexpr size_t help_size = menu_size + sizeof(help_hint) + covered_pixels * sizeof(uint32_t);
        if (extra != page_bytes && extra != page_bytes + center_bytes && extra != menu_size && extra != help_size) return size;
        const auto* tail = static_cast<const unsigned char*>(bytes) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, tail, sizeof(marker));
        const bool picture = marker == picture_tag && extra == page_bytes + center_bytes;
        const bool help = marker == help_tag && extra == help_size;
        const bool menu = help || (marker == menu_tag && extra == menu_size);
        if (!picture && !menu && (marker != tag || extra != page_bytes)) return size;

        Page saved{};
        std::memcpy(saved.data(), tail + sizeof(marker), menu ? sizeof(menu_slot) : sizeof(saved));
        if (picture || menu) {
            uint32_t header[video_resume::header_words]{};
            if (!frame || !saved[0] || saved[0] > last_slot || edges < sizeof(header)) return size;
            std::memcpy(header, bytes, sizeof(header));
            if (header[0] != video_resume::tag || !video_resume::valid_width(header[1]) ||
                edges != video_resume::words(header[1]) * sizeof(uint32_t)) {
                return size;
            }
            if (menu) {
                if (header[1] > roster_floor::width) return size;
                background.frame = frame;
                background.width = header[1];
                background.scene.resize(MenuBackground::pixels);
                std::memcpy(background.scene.data(), tail + menu_bytes, menu_size - menu_bytes);
                if (help) {
                    slot_help = true;
                    background.under_help.resize(center_pixels);
                    std::memcpy(help_hint.data(), tail + menu_size, sizeof(help_hint));
                    const auto* source = tail + menu_size + sizeof(help_hint);
                    for (int y = covered.y; y < covered.y + covered.rows; ++y) {
                        auto* row = background.under_help.data() + y * video_resume::columns + covered.x;
                        std::memcpy(row, source, covered.columns * sizeof(uint32_t));
                        source += covered.columns * sizeof(uint32_t);
                    }
                }
            } else {
                center_width = header[1];
                center.resize(center_pixels);
                std::memcpy(center.data(), tail + page_bytes, center_bytes);
            }
            pending_request = true;
        }
        if (menu) menu_slot = saved[0];
        else page = saved;
        loaded = frame;
        return edges;
    }

    bool has_roster_picture() const { return loaded && (menu_slot || !center.empty()); }

    // Called by the geometry request immediately after load, before the first window update.
    bool take_request() {
        const bool use = pending_request;
        pending_request = false;
        return use;
    }

    // Only the saved frame can reuse the old center. A cold start first draws the following picture.
    bool draw_center(uint64_t frame, std::vector<uint32_t>& wide, unsigned width) {
        const bool matches = loaded && loaded == frame && width == center_width &&
            center.size() == center_pixels && wide.size() == size_t(width) * video_resume::rows;
        if (matches) {
            const unsigned margin = (width - video_resume::columns) / 2;
            for (unsigned y = 0; y < video_resume::rows; ++y) {
                std::copy_n(center.data() + y * video_resume::columns, video_resume::columns,
                            wide.data() + y * width + margin);
            }
        }
        center.clear();
        return matches;
    }

    void finish_update() {
        loaded = observed = 0;
        menu_slot = 0;
        slot_help = false;
        requested = pending_request = false;
        center.clear();
    }

private:
    bool requested = false;
    bool pending_request = false;
    unsigned center_width = 0;
    std::vector<uint32_t> center;
};

inline Transition transition;

template<class Tracker>
void update(Tracker& tracker, const uint32_t* upper, const uint32_t* lower, const uint8_t* ram, uint64_t frame,
            viewer_shop::IconMemory* icons = nullptr) {
    const auto loaded = transition.loaded;
    const bool first = loaded && frame >= loaded && frame - loaded <= 1;
    if (first) {
        tracker.leave();
    }
    tracker.update(upper, lower, ram);
    if (first) {
        if (transition.slot_help) tracker.restore_equipment_hint(transition.menu_slot, transition.help_hint, icons);
        else if (transition.menu_slot) tracker.restore_unit_menu(transition.menu_slot, upper, ram);
        else tracker.restore_prior_job(transition.page, upper, ram);
    }
    transition.finish_update();
}

template<class Tracker>
void remember(const Tracker& tracker, bool accepting, const uint32_t* upper, const uint8_t* ram, uint64_t frame,
              bool unit_menu = false, bool slot_help = false, const viewer_shop::IconMemory* icons = nullptr) {
    if ((unit_menu || slot_help) && !accepting) {
        transition.page = {};
        transition.slot_help = slot_help;
        transition.menu_slot = tracker.stable_menu_slot(slot_help);
        if (slot_help) transition.help_hint = tracker.save_equipment_hint(icons);
        transition.observed = frame;
        return;
    }
    if (!accepting) {
        return;
    }
    transition.page = tracker.save_prior_job(upper, ram);
    transition.observed = frame;
}

} // namespace job_resume
