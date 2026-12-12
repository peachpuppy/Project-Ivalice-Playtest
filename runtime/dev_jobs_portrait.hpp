#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace viewer_jobs_portrait {

struct Sample {
    unsigned screen;
    uint32_t colour;
};

struct Portrait {
    unsigned width, height;
    unsigned left = 0, top = 0; // where the game draws it on the DS lower screen
    std::array<uint32_t, 256> palette;
    std::vector<uint8_t> pixels;
    std::vector<Sample> samples;
};

class Catalog {
    std::vector<Portrait> portraits;

    static unsigned word(const uint8_t* p) { return p[0] | unsigned(p[1]) << 8; }

public:
    bool set(const uint8_t* data, size_t size) {
        portraits.clear();
        if (!data || size < 2) return false;
        const unsigned count = word(data);
        if (!count || count > 512) return false;
        std::vector<Portrait> parsed;
        parsed.reserve(count);
        size_t pos = 2;
        for (unsigned i = 0; i < count; ++i) {
            if (size - pos < 520) return false;
            const auto* p = data + pos;
            const unsigned left = word(p), top = word(p + 2);
            Portrait face{};
            face.left = left;
            face.top = top;
            face.width = word(p + 4);
            face.height = word(p + 6);
            if (!face.width || !face.height || left + face.width > 256 || top + face.height > 192)
                return false;
            const size_t area = face.width * face.height;
            pos += 520;
            if (size - pos < area) return false;
            for (unsigned n = 0; n < 256; ++n) {
                const unsigned colour = word(p + 8 + n * 2);
                auto expand = [colour](int shift) {
                    const unsigned v = colour >> shift & 31;
                    return v << 3 | v >> 2;
                };
                face.palette[n] = expand(0) << 16 | expand(5) << 8 | expand(10);
            }
            face.pixels.assign(data + pos, data + pos + area);
            pos += area;
            // This part of the stock portrait is above the name/HP plate and
            // left of the Jobs list. Match the currently drawn art, including
            // palette and expression; a name or highlighted job cannot identify it.
            for (unsigned y = 105; y < 145; y += 3) {
                if (y < top || y >= top + face.height) continue;
                for (unsigned x = 0; x < 52; x += 3) {
                    if (x < left || x >= left + face.width) continue;
                    const unsigned index = face.pixels[(y - top) * face.width + x - left];
                    if (index) face.samples.push_back({y * 256 + x, face.palette[index] & 0xf8f8f8});
                }
            }
            if (face.samples.size() >= 32) parsed.push_back(std::move(face));
        }
        if (pos != size || parsed.empty()) return false;
        portraits.swap(parsed);
        return true;
    }

    const Portrait* match(const uint32_t* lower, unsigned stride=256) const {
        if (!lower || stride<256) return nullptr;
        const Portrait* selected = nullptr;
        for (const auto& face : portraits) {
            bool matches = true;
            for (const auto& s : face.samples) {
                if ((lower[(s.screen/256)*stride+s.screen%256] & 0xf8f8f8) != s.colour) {
                    matches = false;
                    break;
                }
            }
            if (matches) {
                if (selected) return nullptr;
                selected = &face;
            }
        }
        return selected;
    }

    // The same match while the game fades the screen in or out: every colour is
    // scaled by level/256, so compare with the scaled sample, a few steps apart.
    const Portrait* match_faded(const uint32_t* lower, int level, unsigned stride=256) const {
        if (!lower || stride<256 || level<64 || level>256) return nullptr;
        const Portrait* selected = nullptr;
        for (const auto& face : portraits) {
            bool matches = true;
            for (const auto& s : face.samples) {
                const uint32_t got = lower[(s.screen/256)*stride+s.screen%256];
                for (int shift=0; shift<24 && matches; shift+=8) {
                    const int want = int((s.colour>>shift)&255u)*level/256;
                    const int have = int((got>>shift)&255u);
                    matches = have>=want-10 && have<=want+10;
                }
                if (!matches) break;
            }
            if (matches) {
                if (selected) return nullptr;
                selected = &face;
            }
        }
        return selected;
    }

    template<class Canvas>
    static void draw(const Portrait& face, const Canvas& canvas, int left, int bottom) {
        const int top = bottom - static_cast<int>(face.height);
        for (unsigned y = 0; y < face.height; ++y) {
            for (unsigned x = 0; x < face.width; ++x) {
                const unsigned index = face.pixels[y * face.width + x];
                if (index) canvas.put(left + static_cast<int>(x), top + static_cast<int>(y), face.palette[index]);
            }
        }
    }

    template<class Canvas>
    bool draw(const uint32_t* lower, const Canvas& canvas, int left, int bottom) const {
        const auto* face = match(lower);
        if (!face) return false;
        draw(*face, canvas, left, bottom);
        return true;
    }
};

} // namespace viewer_jobs_portrait
