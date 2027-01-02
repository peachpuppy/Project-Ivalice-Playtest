#pragma once
// What a save state needs in addition while a page of Unit Info is open. Some of what our pages show is no longer in
// game memory at that moment: the unit's page before a job change, or the roster behind the Unit Menu. It is saved
// behind the edges of the wide picture (dev_video_resume.hpp) and used until the game has drawn its next pictures.

#include "dev_video_resume.hpp"
#include "dev_roster_floor.hpp"
#include "dev_page_resume.hpp"
#include "dev_page_under_help.hpp"
#include "dev_ui_roster_pieces.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace viewer_shop {
struct IconMemory;
}

namespace job_resume {

// The unit's page as the tracker keeps it. During a job change the game rewrites the unit in memory before it draws the
// page anew, so the page before the change is saved.
using Page = std::array<uint32_t, 18>;
constexpr uint32_t tag = 0x31424f4a;         // JOB1
constexpr uint32_t picture_tag = 0x32424f4a; // JOB2, same page followed by the wide picture's center
constexpr uint32_t menu_tag = 0x31554e4d;    // MNU1, one roster slot and the full roster background
constexpr uint32_t help_tag = 0x31504c48;    // HLP1, also includes the slots behind Equipment Help
constexpr auto covered = page_under_help::drawn_part;
constexpr size_t covered_pixels = covered.columns * covered.rows;
constexpr int unit_view = 1; // exact packed mode without a change to the roster's position
constexpr size_t center_pixels = size_t(video_resume::columns) * video_resume::rows;
constexpr uint32_t last_slot = 32; // one-based index in the clan roster

// The roster behind the Unit Menu or behind the Help of Change Equipment. The window has to ask two pictures ahead for
// a roster without the game's own menu on it. After loading, the saved one stands there until the first such picture
// comes.
struct MenuBackground {
    static constexpr size_t pixels = roster_floor::width * (roster_floor::above + roster_floor::rows);
    uint64_t frame = 0;
    unsigned width = 0;
    std::vector<uint32_t> scene;
    std::vector<uint32_t> under_help;
    page_under_help::Window crystal{};
    bool found_pointer = false;

    bool ready(uint64_t current, unsigned columns) const {
        return frame && current >= frame && current - frame < 2 && width == columns && scene.size() == pixels;
    }

    // The crystal over the chosen unit moves while the background stands still. It can be copied from the lower screen
    // if it is the only one and nothing lies over it: around it that screen has to be the same as the saved roster.
    void observe_pointer(const dev_ui::Card& card, uint32_t texture, const uint32_t* lower) {
        if (under_help.empty() || !lower || !dev_ui::is_pointer_piece(card, texture)) {
            return;
        }
        crystal = {};
        if (found_pointer) {
            return;
        }
        found_pointer = true;
        constexpr int travel = 4; // include the old pose when the pointer bobs vertically
        if (card.x0 < 0 || card.y0 < travel || card.x1 >= int(video_resume::columns) ||
            card.y1 >= int(video_resume::rows) - travel || !ready(frame, width) || !video_resume::valid_width(width) ||
            width > roster_floor::width) {
            return;
        }
        const int left = card.x0;
        const int top = card.y0 - travel;
        const int right = card.x1 + 1;
        const int bottom = card.y1 + travel + 1;
        const unsigned margin = (width - video_resume::columns) / 2;
        for (int y = top; y < bottom; ++y) {
            const auto* row = scene.data() + (roster_floor::above + y) * roster_floor::width + margin;
            for (int x = left; x < right; ++x) {
                if ((row[x] ^ lower[y * video_resume::columns + x]) & 0xffffffu) {
                    return;
                }
            }
        }
        crystal = {left, top, right - left, bottom - top};
    }

    bool draw(uint64_t current, unsigned columns, std::vector<uint32_t>& wide, const uint32_t* lower = nullptr) const {
        if (!ready(current, columns) || wide.size() != size_t(columns) * video_resume::rows) {
            return false;
        }
        for (unsigned y = 0; y < video_resume::rows; ++y) {
            const auto* row = scene.data() + (roster_floor::above + y) * roster_floor::width;
            std::copy_n(row, columns, wide.data() + y * columns);
        }
        if (current != frame && crystal.is_open() && lower) {
            // The background is held for one more picture, but the crystal has already moved.
            const unsigned margin = (columns - video_resume::columns) / 2;
            for (int y = crystal.y; y < crystal.y + crystal.rows; ++y) {
                const auto* source = lower + y * video_resume::columns + crystal.x;
                std::copy_n(source, crystal.columns, wide.data() + y * columns + margin + crystal.x);
            }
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

    // Only a picture that was drawn in this mode and is followed by another one can be used again.
    void record_request(uint64_t frame, int packed_mode) {
        requested = frame && observed == frame && packed_mode == unit_view;
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (!sides.empty() && observed == frame && !menu_slot && page[0]) {
            sides.push_back(tag);
            sides.insert(sides.end(), page.begin(), page.end());
        }
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame, int completed_mode, const std::vector<uint32_t>& wide,
                unsigned width, const uint32_t* floor = nullptr, const std::vector<uint32_t>* rows = nullptr) const {
        if (!requested || completed_mode != unit_view || !video_resume::valid_width(width) ||
            wide.size() != size_t(width) * video_resume::rows || sides.size() != video_resume::words(width) ||
            sides[0] != video_resume::tag || sides[1] != width || page[0] > last_slot) {
            append(sides, frame);
            return;
        }
        if (!frame || observed != frame || menu_slot > last_slot || (!menu_slot && !page[0])) {
            return;
        }
        if (menu_slot) {
            append_menu(sides, wide, width, floor, rows);
        } else {
            append_page_and_center(sides, wide, width);
        }
    }

    // Returns how many bytes belong to the edges: all of them if there is nothing of ours behind the edges.
    size_t read(const void* bytes, size_t bytes_there, size_t edge_bytes, uint64_t frame) {
        *this = {};
        if (!bytes || !edge_bytes || bytes_there < edge_bytes) {
            return bytes_there;
        }
        const auto* tail = static_cast<const unsigned char*>(bytes) + edge_bytes;
        const uint32_t kind = kind_of_tail(tail, bytes_there - edge_bytes);
        if (!kind) {
            return bytes_there;
        }
        const bool has_menu = kind == menu_tag || kind == help_tag;
        Page saved{};
        std::memcpy(saved.data(), tail + sizeof(kind), has_menu ? sizeof(menu_slot) : sizeof(saved));
        if (kind != tag) {
            const unsigned width = width_of_edges(bytes, edge_bytes);
            const bool has_slot = saved[0] && saved[0] <= last_slot;
            if (!frame || !has_slot || !width || (has_menu && width > roster_floor::width)) {
                return bytes_there;
            }
            if (has_menu) {
                read_background(tail, width, frame, kind == help_tag);
            } else {
                center_width = width;
                center.resize(center_pixels);
                std::memcpy(center.data(), tail + page_bytes, center_pixels * sizeof(uint32_t));
            }
            pending_request = true;
        }
        if (has_menu) {
            menu_slot = saved[0];
        } else {
            page = saved;
        }
        loaded = frame;
        return edge_bytes;
    }

    bool has_roster_picture() const { return loaded && (menu_slot || !center.empty()); }

    // True once after loading: the first picture needs the mode of these pages before a window has asked for it.
    bool take_request() {
        const bool is_pending = pending_request;
        pending_request = false;
        return is_pending;
    }

    // The middle of the wide picture belongs to the saved picture only, not to the one after it.
    bool draw_center(uint64_t frame, std::vector<uint32_t>& wide, unsigned width) {
        const bool is_same_picture = loaded && loaded == frame && width == center_width &&
                                     center.size() == center_pixels &&
                                     wide.size() == size_t(width) * video_resume::rows;
        if (is_same_picture) {
            const unsigned margin = (width - video_resume::columns) / 2;
            for (unsigned y = 0; y < video_resume::rows; ++y) {
                std::copy_n(center.data() + y * video_resume::columns, video_resume::columns,
                            wide.data() + y * width + margin);
            }
        }
        center.clear();
        return is_same_picture;
    }

    void finish_update() {
        loaded = observed = 0;
        menu_slot = 0;
        slot_help = false;
        requested = pending_request = false;
        center.clear();
    }

private:
    // What follows the edges in the saved state, each with its tag in front.
    static constexpr size_t page_bytes = sizeof(tag) + sizeof(Page);
    static constexpr size_t picture_bytes = page_bytes + center_pixels * sizeof(uint32_t);
    static constexpr size_t scene_at = sizeof(menu_tag) + sizeof(menu_slot);
    static constexpr size_t menu_bytes = scene_at + MenuBackground::pixels * sizeof(uint32_t);
    static constexpr size_t help_bytes = menu_bytes + sizeof(help_hint) + covered_pixels * sizeof(uint32_t);

    // The tag, if the size fits it. 0: this is none of ours.
    static uint32_t kind_of_tail(const unsigned char* tail, size_t size) {
        const std::array<std::pair<uint32_t, size_t>, 4> kinds{
            {{tag, page_bytes}, {picture_tag, picture_bytes}, {menu_tag, menu_bytes}, {help_tag, help_bytes}}};
        for (const auto& [kind, bytes] : kinds) {
            if (size == bytes && std::memcmp(tail, &kind, sizeof(kind)) == 0) {
                return kind;
            }
        }
        return 0;
    }

    // Of the wide picture whose edges these are. 0: they are damaged.
    static unsigned width_of_edges(const void* bytes, size_t edge_bytes) {
        uint32_t header[video_resume::header_words]{};
        if (edge_bytes < sizeof(header)) {
            return 0;
        }
        std::memcpy(header, bytes, sizeof(header));
        const uint32_t width = header[1];
        const bool is_whole = header[0] == video_resume::tag && video_resume::valid_width(width) &&
                              edge_bytes == video_resume::words(width) * sizeof(uint32_t);
        return is_whole ? width : 0;
    }

    void read_background(const unsigned char* tail, unsigned width, uint64_t frame, bool has_help) {
        background.frame = frame;
        background.width = width;
        background.scene.resize(MenuBackground::pixels);
        std::memcpy(background.scene.data(), tail + scene_at, menu_bytes - scene_at);
        if (!has_help) {
            return;
        }
        slot_help = true;
        background.under_help.resize(center_pixels);
        std::memcpy(help_hint.data(), tail + menu_bytes, sizeof(help_hint));
        const auto* source = tail + menu_bytes + sizeof(help_hint);
        for (int y = covered.y; y < covered.y + covered.rows; ++y) {
            auto* row = background.under_help.data() + y * video_resume::columns + covered.x;
            std::memcpy(row, source, covered.columns * sizeof(uint32_t));
            source += covered.columns * sizeof(uint32_t);
        }
    }

    // The unit's place in the roster and the whole roster picture; with Help open also the slots behind it.
    void append_menu(std::vector<uint32_t>& sides, const std::vector<uint32_t>& wide, unsigned width,
                     const uint32_t* floor, const std::vector<uint32_t>* rows) const {
        if (!floor || width > roster_floor::width || (slot_help && (!rows || rows->size() != center_pixels))) {
            return;
        }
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
    }

    // The unit's page before the job change, and the part of the wide picture between the edges.
    void append_page_and_center(std::vector<uint32_t>& sides, const std::vector<uint32_t>& wide, unsigned width) const {
        sides.reserve(sides.size() + 1 + page.size() + center_pixels);
        sides.push_back(picture_tag);
        sides.insert(sides.end(), page.begin(), page.end());
        const unsigned margin = (width - video_resume::columns) / 2;
        for (unsigned y = 0; y < video_resume::rows; ++y) {
            const auto start = wide.begin() + y * width + margin;
            sides.insert(sides.end(), start, start + video_resume::columns);
        }
    }

    bool requested = false;
    bool pending_request = false;
    unsigned center_width = 0;
    std::vector<uint32_t> center;
};

inline Transition transition;

constexpr size_t page_values = 4; // Tracker::HelpHint

template <class Tracker>
void update(Tracker& tracker, const uint32_t* upper, const uint32_t* lower, const uint8_t* ram, uint64_t frame,
            viewer_shop::IconMemory* icons = nullptr) {
    const auto loaded = transition.loaded;
    const bool is_first_after_load = loaded && frame >= loaded && frame - loaded <= 1;
    const auto values = page_resume::record.take(page_resume::Kind::unit_info, frame);
    if (is_first_after_load || !values.empty()) {
        tracker.leave();
    }
    tracker.update(upper, lower, ram);
    if (is_first_after_load) {
        if (transition.slot_help) {
            tracker.restore_equipment_hint(transition.menu_slot, transition.help_hint, icons);
        } else if (transition.menu_slot) {
            tracker.restore_unit_menu(transition.menu_slot, upper, ram);
        } else {
            tracker.restore_prior_job(transition.page, upper, ram);
        }
    }
    if (values.size() == page_values && !tracker.active) {
        tracker.restore_equipment_hint(tracker.stable_menu_slot(true), {values[0], values[1], values[2], values[3]});
    }
    transition.finish_update();
}

template <class Tracker>
void remember(const Tracker& tracker, bool accepting, const uint32_t* upper, const uint8_t* ram, uint64_t frame,
              bool unit_menu = false, bool slot_help = false, const viewer_shop::IconMemory* icons = nullptr) {
    if (const auto values = tracker.save_page_values(); values[0]) {
        page_resume::record.remember(page_resume::Kind::unit_info, frame, {values.begin(), values.end()});
    }
    if ((unit_menu || slot_help) && !accepting) {
        transition.page = {};
        transition.slot_help = slot_help;
        transition.menu_slot = tracker.stable_menu_slot(slot_help);
        if (slot_help) {
            transition.help_hint = tracker.save_equipment_hint(icons);
        }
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
