#pragma once
// What a save state needs in addition while Unit Info is open in a battle: the field without the game's windows, which
// lies behind our pages (dev_battle_unit_view.hpp). A state has only the DS's own picture, with those windows on it, and
// the window has to ask two pictures ahead for one without them. So the finished 16:9 picture is saved behind the edges
// of the wide picture (dev_video_resume.hpp) and stands there for the first two pictures after loading.
#include "dev_video_resume.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace battle_unit_resume {

constexpr uint32_t tag = 0x31495542; // BUI1

struct Field {
    // `picture`: the finished one, drawn without the game's windows.
    void append(std::vector<uint32_t>& sides, const std::vector<uint32_t>& picture, unsigned width) const {
        if (!video_resume::valid_width(width) || sides.size() != video_resume::words(width) ||
            picture.size() != pixels(width)) {
            return;
        }
        sides.push_back(tag);
        sides.insert(sides.end(), picture.begin(), picture.end());
    }

    // Returns how many bytes belong to the edges: all of them if there is nothing of ours behind the edges.
    size_t read(const void* data, size_t size, size_t edges, uint64_t frame) {
        *this = {};
        constexpr size_t header_words = 2; // of the edges: their tag and the width
        const bool has_edges = data && frame && edges >= header_words * sizeof(uint32_t);
        if (!has_edges || size < edges || size - edges < sizeof(tag)) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data);
        uint32_t header[header_words]{};
        uint32_t marker = 0;
        std::memcpy(header, start, sizeof(header));
        std::memcpy(&marker, start + edges, sizeof(marker));
        const unsigned width = header[1];
        const bool is_ours = marker == tag && header[0] == video_resume::tag && video_resume::valid_width(width) &&
                             size == edges + sizeof(tag) + pixels(width) * sizeof(uint32_t);
        if (!is_ours) {
            return size;
        }
        kept.resize(pixels(width));
        std::memcpy(kept.data(), start + edges + sizeof(tag), kept.size() * sizeof(uint32_t));
        loaded = frame;
        return edges;
    }

    bool draw(uint64_t frame, unsigned width, std::vector<uint32_t>& picture) {
        constexpr uint64_t pictures = 2;
        if (!loaded || frame < loaded || frame - loaded >= pictures || kept.size() != pixels(width) ||
            picture.size() != kept.size()) {
            *this = {};
            return false;
        }
        picture = kept;
        return true;
    }

private:
    uint64_t loaded = 0;
    std::vector<uint32_t> kept;

    static size_t pixels(unsigned width) { return size_t(width) * video_resume::rows; }
};

inline Field field;

} // namespace battle_unit_resume
