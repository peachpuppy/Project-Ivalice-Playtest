#pragma once
// The materials list hides the recipe name. A moving question also covers the last clean page.
// The window supplies the row and dev_video.cpp writes it alongside the saved scene.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace bazaar_resume {

constexpr uint32_t tag = 0x31525a42; // BZR1
constexpr int width = 127;
constexpr int pixels = width * 16;

constexpr int page_pixels = 384 * 216;
constexpr int fields = 6; // slot, category slide and loot count for this picture and the following one

struct Title {
    uint32_t motion[fields]{};
    std::vector<uint32_t> under;
    std::vector<uint32_t> row;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    template<class Picture, class Reading>
    void remember(const std::vector<uint32_t>& name, uint64_t frame, const Picture& picture,
                  const Reading& reading, const std::vector<uint32_t>* background) {
        if (name.size() != pixels || !frame) {
            *this = {};
            return;
        }
        if (row != name) row = name;
        motion[0] = picture.slot + 1;
        motion[1] = picture.slide.words;
        motion[2] = picture.kinds;
        motion[3] = reading.slot + 1;
        motion[4] = reading.slide.words;
        motion[5] = reading.loot_kinds;
        if (background && background->size() == page_pixels) {
            if (under.empty() || shown + 1 != frame) under = *background;
        } else {
            under.clear();
        }
        shown = frame;
        loaded = 0;
    }

    void append(std::vector<uint32_t>& scene, uint64_t frame) const {
        if (!frame || shown != frame || scene.empty() || row.size() != pixels) return;
        scene.push_back(tag);
        scene.insert(scene.end(), motion, motion + fields);
        scene.insert(scene.end(), row.begin(), row.end());
        scene.insert(scene.end(), under.begin(), under.end());
    }

    std::size_t read(const void* data, std::size_t bytes, std::size_t edges, uint64_t frame) {
        *this = {};
        constexpr std::size_t size = (pixels + 1 + fields) * sizeof(uint32_t);
        if (!data || !frame || !edges || bytes < edges) return bytes;
        const auto extra = bytes - edges;
        if (extra != size && extra != size + page_pixels * sizeof(uint32_t)) return bytes;
        const auto* start = static_cast<const unsigned char*>(data) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag) return bytes;
        std::memcpy(motion, start + sizeof(marker), sizeof(motion));
        for (int i : {0, 3}) {
            if (motion[i] > 3 || motion[i + 1] > 4096 || motion[i + 2] > 3) return bytes;
        }
        if (extra > size) {
            under.resize(page_pixels);
            std::memcpy(under.data(), start + size, extra - size);
        }
        row.resize(pixels);
        std::memcpy(row.data(), start + sizeof(marker) + sizeof(motion), pixels * sizeof(uint32_t));
        loaded = frame;
        return edges;
    }

    template<class Reading>
    bool take(std::vector<uint32_t>& name, uint64_t frame, Reading& previous, std::vector<uint32_t>& background) {
        if (!loaded) return false;
        const bool ready = frame >= loaded && frame - loaded <= 1;
        if (ready) {
            const int i = frame == loaded ? 0 : 3;
            previous.slot = static_cast<int>(motion[i]) - 1;
            previous.slide.words = static_cast<int>(motion[i + 1]);
            previous.loot_kinds = static_cast<int>(motion[i + 2]);
            name.swap(row);
            background.swap(under);
        }
        *this = {};
        return ready;
    }
};

inline Title title;

} // namespace bazaar_resume
