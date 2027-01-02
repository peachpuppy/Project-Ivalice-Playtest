#pragma once

// A snapshot contains the original two screens. Preserve only the extra columns of a finished wide
// picture. The 3D rows belonging to the previous scene cannot be used to fill them after a rewind.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace video_resume {

constexpr unsigned columns = 256;
constexpr unsigned rows = 192;
constexpr unsigned max_width = 448;
constexpr uint32_t tag = 0x31444957; // WID1
constexpr unsigned header_words = 3;
constexpr uint32_t settled_queue = 8u; // independent of the three geometry bits

constexpr uint32_t area_strip = 16u;
constexpr uint32_t world_strip = 32u;
constexpr uint32_t menu_button = 64u;        // the clan's button beside the menu of a house or of the area map
constexpr uint32_t world_menu_button = 128u; // and beside the one of the world map
constexpr uint32_t map_strips = area_strip | world_strip | menu_button | world_menu_button;
constexpr unsigned row_shift = 8;
constexpr uint32_t row_mask = 0xffu << row_shift;

// The restored picture precedes a fresh layout pass. Keep the actual panel row, plus one so zero means absent.
inline uint32_t with_panel_row(uint32_t strip, int top) {
    if (strip != area_strip) return strip;
    if (top < 0 || static_cast<unsigned>(top) >= rows) return 0;
    return area_strip | (static_cast<uint32_t>(top + 1) << row_shift);
}

// The settled clan button, and on a map the date and Gil strip, stay in place on reload. An open page and its
// input guard belong to the window and must never be opened by the save state.
struct MapStrip {
    uint64_t shown_frame = 0;
    uint32_t shown = 0;
    uint64_t loaded_frame = 0;
    uint32_t loaded = 0;

    void expect(uint32_t strip, uint64_t frame) {
        *this = {};
        loaded = strip;
        loaded_frame = frame;
    }

    uint32_t take(uint64_t frame) {
        const bool on_time = frame >= loaded_frame && frame - loaded_frame <= 1;
        const uint32_t strip = on_time ? loaded : 0;
        loaded = 0;
        return strip;
    }

    void remember(uint32_t strip, uint64_t frame) {
        shown_frame = frame;
        shown = strip;
    }

    uint32_t flags(uint64_t frame) const {
        return frame && frame == shown_frame ? shown : 0;
    }
};

inline MapStrip map_strip;

// The turn queue follows a pose only on its second appearance. A running window first
// shows the saved frame, while a new process can start with the following frame.
struct TurnStrip {
    uint64_t settled_frame = 0;
    uint64_t loaded_frame = 0;
    std::vector<uint32_t> upper;
    std::vector<uint32_t> previous;

    void expect(uint64_t frame) {
        settled_frame = 0;
        loaded_frame = frame;
        upper.clear();
        previous.clear();
    }

    // The renderer keeps two screen pairs, upper then lower, in each state.
    void read_screens(unsigned front, const void* data, size_t bytes) {
        constexpr size_t pixels = columns * rows;
        constexpr size_t screen_bytes = pixels * sizeof(uint32_t);
        if (!loaded_frame || !data || front > 1 || bytes != 4 * screen_bytes) {
            return;
        }
        const auto* start = static_cast<const unsigned char*>(data);
        upper.resize(pixels);
        previous.resize(pixels);
        std::memcpy(upper.data(), start + 2 * front * screen_bytes, screen_bytes);
        std::memcpy(previous.data(), start + 2 * (1 - front) * screen_bytes, screen_bytes);
    }

    std::vector<uint32_t> take(uint64_t frame, const uint32_t* pixels, unsigned first_row) {
        if (upper.empty()) {
            return {};
        }
        const bool in_time = frame >= loaded_frame && frame - loaded_frame <= 1;
        std::vector<uint32_t> pose;
        if (in_time && pixels && first_row < rows &&
            std::equal(upper.begin() + first_row * columns, upper.end(), pixels + first_row * columns)) {
            pose.swap(frame == loaded_frame ? previous : upper);
        }
        expect(0);
        return pose;
    }
};

inline TurnStrip turn_strip;

inline bool valid_width(unsigned width) {
    return width > columns && width <= max_width && width % 2 == 0;
}

inline size_t words(unsigned width) {
    return header_words + size_t(width - columns) * rows;
}

// Store left then right for each row. The center always comes from the restored game.
inline std::vector<uint32_t> save(const std::vector<uint32_t>& picture, unsigned width, uint32_t flags) {
    if (!valid_width(width) || picture.size() != size_t(width) * rows) {
        return {};
    }
    const unsigned margin = (width - columns) / 2;
    std::vector<uint32_t> data(words(width));
    data[0] = tag;
    data[1] = width;
    data[2] = flags;
    auto output = data.begin() + header_words;
    for (unsigned y = 0; y < rows; ++y) {
        const auto row = picture.begin() + y * width;
        output = std::copy_n(row, margin, output);
        output = std::copy_n(row + margin + columns, margin, output);
    }
    return data;
}

struct Sides {
    std::vector<uint32_t> data;

    void load(const void* bytes, size_t size, unsigned width) {
        data.clear();
        if (!bytes || !valid_width(width) || size != words(width) * sizeof(uint32_t)) {
            return;
        }
        // Sections in a state file need not start on a word boundary.
        data.resize(words(width));
        std::memcpy(data.data(), bytes, size);
        const uint32_t strip = data[2] & map_strips;
        const bool conflicting = (strip & (strip - 1)) || (strip && has_settled_queue());
        const bool bad_row = (strip == area_strip) != (panel_top() >= 0) || panel_top() >= static_cast<int>(rows);
        if (data[0] != tag || data[1] != width || conflicting || bad_row || hud() > 7 || (data[2] && hud() < 4)) {
            data.clear();
        }
    }

    uint32_t hud() const {
        return data.empty() ? 0 : data[2] & ~(settled_queue | map_strips | row_mask);
    }

    int panel_top() const {
        return data.empty() ? -1 : static_cast<int>((data[2] & row_mask) >> row_shift) - 1;
    }

    uint32_t settled_map() const {
        return data.empty() ? 0 : data[2] & map_strips;
    }

    bool has_settled_queue() const {
        return !data.empty() && (data[2] & settled_queue) != 0;
    }

    // Old states lack side pixels. Use the same nearest edge as an empty 3D row.
    void draw(const uint32_t* native, unsigned width, std::vector<uint32_t>& picture) const {
        if (!valid_width(width) || !native) {
            picture.clear();
            return;
        }
        const unsigned margin = (width - columns) / 2;
        picture.resize(size_t(width) * rows);
        for (unsigned y = 0; y < rows; ++y) {
            auto* row = picture.data() + y * width;
            const auto* source = native + y * columns;
            std::copy_n(source, columns, row + margin);
            if (data.size() == words(width)) {
                const auto* sides = data.data() + header_words + y * (width - columns);
                std::copy_n(sides, margin, row);
                std::copy_n(sides + margin, margin, row + margin + columns);
            } else {
                std::fill_n(row, margin, source[0]);
                std::fill_n(row + margin + columns, margin, source[columns - 1]);
            }
        }
    }
};

// Behind our pages the 3D picture is drawn without the game's tabs, buttons and lists. The window asks for that after
// each picture for the one after it, and a state would lose both: the finished picture's middle, which cannot be drawn
// again, and what was asked for the next one. This is the last part of what is saved, behind the part of the open page.
struct Middle {
    static constexpr uint32_t tag = 0x3144494d; // MID1
    static constexpr size_t pixels = size_t(columns) * rows;
    static constexpr size_t bytes = (3 + pixels) * sizeof(uint32_t);

    uint64_t frame = 0;
    uint32_t mode = 0;    // the page this picture was drawn for, as dev_video_presented_ui_mode packs it
    uint32_t request = 0; // and the one asked for the next picture
    std::vector<uint32_t> picture;

    // Nothing is saved if both pictures are the game's own: the state has those anyway.
    static void append(std::vector<uint32_t>& sides, const std::vector<uint32_t>& wide, unsigned width,
                       const uint32_t* native, uint32_t mode, uint32_t request) {
        if (sides.empty() || !native || !valid_width(width) || wide.size() != size_t(width) * rows) {
            return;
        }
        const unsigned margin = (width - columns) / 2;
        bool is_native = true;
        for (unsigned y = 0; y < rows && is_native; ++y) {
            const auto row = wide.begin() + y * width + margin;
            is_native = std::equal(row, row + columns, native + y * columns);
        }
        if (is_native && !request) {
            return;
        }
        sides.reserve(sides.size() + 3 + pixels);
        sides.push_back(tag);
        sides.push_back(mode);
        sides.push_back(request);
        for (unsigned y = 0; y < rows; ++y) {
            const auto row = wide.begin() + y * width + margin;
            sides.insert(sides.end(), row, row + columns);
        }
    }

    // Returns the bytes left for the edges and the part of the open page.
    size_t read(const void* data, size_t size, size_t edges, uint64_t loaded_frame) {
        *this = {};
        if (!data || !edges || size < edges + bytes) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data) + (size - bytes);
        uint32_t marker = 0;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag) {
            return size;
        }
        start += sizeof(marker);
        std::memcpy(&mode, start, sizeof(mode));
        start += sizeof(mode);
        std::memcpy(&request, start, sizeof(request));
        start += sizeof(request);
        picture.resize(pixels);
        std::memcpy(picture.data(), start, pixels * sizeof(uint32_t));
        frame = loaded_frame;
        return size - bytes;
    }

    bool draw(uint64_t current, std::vector<uint32_t>& wide, unsigned width) const {
        if (!frame || frame != current || picture.size() != pixels || !valid_width(width) ||
            wide.size() != size_t(width) * rows) {
            return false;
        }
        const unsigned margin = (width - columns) / 2;
        for (unsigned y = 0; y < rows; ++y) {
            std::copy_n(picture.begin() + y * columns, columns, wide.begin() + y * width + margin);
        }
        return true;
    }
};

} // namespace video_resume
