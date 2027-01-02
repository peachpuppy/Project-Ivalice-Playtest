#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cstdint>

// Private preview artwork is supplied by its launcher. A missing or malformed
// pack leaves the ordinary title and every other screen available.
//
// Recognising the title (ws6, 2026-11-28): the game's title background has a
// moving light shimmer and fades in/out through black. An exact match of the
// six check pixels dropped the crest for ~100 frames at a time (961-74 window,
// frames 1340-1440: the old 4:3 title popped back in). Now: the fade level is
// estimated from the check pixels (median ratio to the stored colours), and the
// title counts as shown when at least 4 of the 6 pixels are within a small
// tolerance of the stored colour at that level and none is far off. The crest is drawn at the same
// fade level, so it fades with the game instead of popping in afterwards.
namespace title_crest {
constexpr int sample[] = {32 * 256 + 52,  68 * 256 + 117,  81 * 256 + 235,
                          158 * 256 + 16, 169 * 256 + 229, 102 * 256 + 192};
constexpr int full = 256;     // fade level of a fully lit picture
constexpr int tolerance = 14; // per colour channel, 8-bit: "close"
constexpr int shimmer = 64;   // the shimmer moves at most two check pixels by up to ~45

inline int channel(uint32_t colour, int index) {
    return static_cast<int>((colour >> (8 * index)) & 255u);
}

// Fade level 1..256 of the title on `lower`, or 0 when it is not the title.
inline int level(const uint32_t* lower, const std::array<uint32_t, 6>& signature) {
    std::array<int, 6> ratio{};
    for (size_t i = 0; i < signature.size(); ++i) {
        int got = 0;
        int want = 0;
        for (int channel_index = 0; channel_index < 3; ++channel_index) {
            got += channel(lower[sample[i]], channel_index);
            want += channel(signature[i], channel_index);
        }
        ratio[i] = want ? std::min(got * full / want, 2 * full) : 0;
    }
    std::array<int, 6> sorted = ratio;
    std::sort(sorted.begin(), sorted.end());
    const int fade = std::min((sorted[2] + sorted[3]) / 2, full);
    if (fade < 16) {
        return 0; // (nearly) black: nothing to recognise
    }
    // ws6 (961-90 log): the shimmer's peak moves one check pixel ~73 off (frames
    // 1040-1047 dropped the crest), so one far-off pixel is allowed; a dark
    // fade-in of another screen (save list, frames 2032-2035) matched a dim title,
    // so a close pixel must also keep the title's hue (green not below red).
    int close_count = 0;
    int far_count = 0;
    for (size_t i = 0; i < signature.size(); ++i) {
        const uint32_t got = lower[sample[i]];
        int largest_difference = 0;
        for (int channel_index = 0; channel_index < 3; ++channel_index) {
            largest_difference =
                std::max(largest_difference,
                         std::abs(channel(got, channel_index) - channel(signature[i], channel_index) * fade / full));
        }
        far_count += largest_difference > shimmer;
        const bool has_title_hue =
            channel(signature[i], 1) < channel(signature[i], 2) || channel(got, 1) >= channel(got, 2);
        close_count += largest_difference <= tolerance && has_title_hue;
    }
    return close_count >= 4 && far_count <= 1 ? fade : 0;
}

inline uint32_t dim(uint32_t colour, int fade) {
    if (fade >= full) {
        return colour & 0xffffffu;
    }
    uint32_t result = 0;
    for (int i = 0; i < 3; ++i) {
        result |= static_cast<uint32_t>(channel(colour, i) * fade / full) << (8 * i);
    }
    return result;
}

// ---- Widescreen title v3 (2026-11-29) ------------------------------------
// A v3 art file holds a 16:9 background + crest picture only. The game's own
// lower screen supplies the logo, lettering, menu, sword and copyright: every
// lower-screen pixel that is not crest "paper" is drawn on top at text_scale.
// The game's book shimmer is kept by moving its light (game pixel minus the
// unlit paper under it) onto the art's crest, which is registered to the
// game's stacked screens. The game's long selection bar is paper-coloured, so
// it drops out; one short glow is drawn behind the selected label instead.
// Colours are tested before the fade (unfade) so fading never changes a class.
// Measured on 24 headless title frames (966, Wood Village test save, 1300-1700).
constexpr int menu_rows[5][2] = {{97, 112}, {112, 128}, {128, 143}, {143, 158}, {158, 174}}; // DS y bands
// label columns; the sword sits left of 105
constexpr int label_left = 105;
constexpr int label_right = 240;
constexpr int copyright_top = 179;

inline uint32_t unfade(uint32_t colour, int fade) {
    if (fade >= full) {
        return colour & 0xffffffu;
    }
    uint32_t result = 0;
    for (int i = 0; i < 3; ++i) {
        result |= static_cast<uint32_t>(std::min(255, channel(colour, i) * full / std::max(fade, 1))) << (8 * i);
    }
    return result;
}

// Crest colours: the title's teal ramp, or the yellow-green light added to it
// by the shimmer and by the old selection bar.
inline bool is_crest_paper(uint32_t colour) {
    const int red = channel(colour, 2);
    const int green = channel(colour, 1);
    const int blue = channel(colour, 0);
    const bool is_teal = green >= 50 && green - red >= 23 && green - red <= 110 && green - blue >= -36;
    const bool is_lit = green >= 0xa0 && green >= red - 8 && green - blue >= 0x18;
    // dark crest under the warm shimmer ring (olive)
    const bool is_warm = green >= 0x60 && green >= red && green - blue >= 0x18;
    return is_teal || is_lit || is_warm;
}

// The copyright line's light blue-grey letters (blue above green) look like dark paper otherwise.
inline bool is_copyright_letter(uint32_t colour) {
    return channel(colour, 2) >= 0x30 && channel(colour, 0) >= channel(colour, 1);
}

// Warm light motes of the shimmer (never a menu colour outside the selected row).
inline bool is_sparkle(uint32_t colour) {
    return channel(colour, 2) > channel(colour, 1) && channel(colour, 1) >= 0x90;
}

// Fill colour of the selected label.
inline bool is_orange(uint32_t colour) {
    const int red = channel(colour, 2);
    const int green = channel(colour, 1);
    const int blue = channel(colour, 0);
    return red >= 0xd0 && green > 0x50 && green < 0xc0 && blue < 0x80;
}
} // namespace title_crest

// Per-frame state of the v3 title (portable: no window-system calls).
struct TitleWide {
    static constexpr int ds_w = 256;
    static constexpr int ds_h = 192;
    int w = 0;
    int h = 0;
    int text_x = 0;
    int text_y = 0;
    int text_scale = 3;
    // art = crest + ds_stacked * scale, all x256
    int crest_x = 0;
    int crest_y = 0;
    int crest_scale = 0;
    std::vector<uint32_t> art;
    std::vector<uint32_t> dimmed;
    std::vector<uint32_t> frame;
    int dimmed_fade = -1;
    std::vector<uint8_t> text = std::vector<uint8_t>(ds_w * ds_h, 0);           // 1 = drawn from the game
    std::vector<uint8_t> base = std::vector<uint8_t>(ds_w * ds_h * 2 * 3, 255); // unlit paper, stacked screens
    std::vector<uint8_t> base_ok = std::vector<uint8_t>(ds_w * ds_h * 2, 0);
    std::vector<float> light = std::vector<float>(ds_w * ds_h * 2 * 3, 0.f);
    std::vector<uint8_t> light_known = std::vector<uint8_t>(ds_w * ds_h * 2, 0); // scratch: light known here
    // scratch: area sums
    std::vector<float> area_sums = std::vector<float>(static_cast<size_t>(ds_w + 1) * (ds_h * 2 + 1) * 4, 0.f);
    std::vector<float> row_light = std::vector<float>(ds_w * 3, 0.f); // scratch: one art row
    // art column -> DS column
    std::vector<int> crest_column;
    std::vector<float> crest_column_part;
    int selected = -1;
    int label_first = 0;
    int label_last = 0;
    uint64_t ticks = 0;
    static constexpr float light_gain = 0.9f;

    bool valid() const { return w > 0 && art.size() == static_cast<size_t>(w) * h; }

    void reset() {
        std::fill(base_ok.begin(), base_ok.end(), uint8_t{0});
        selected = -1;
    }

    // The numbers of the art file, in its order.
    struct ArtHeader {
        int32_t version = 0;
        int32_t w = 0;
        int32_t h = 0;
        int32_t text_x = 0;
        int32_t text_y = 0;
        int32_t text_scale = 0;
        int32_t crest_x = 0;
        int32_t crest_y = 0;
        int32_t crest_scale = 0;

        bool is_usable() const {
            const bool has_good_sizes = version == 3 && w >= 256 && w <= 4096 && h >= 192 && h <= 4096 &&
                                        text_scale >= 1 && text_scale <= 8 && crest_scale >= 64;
            // Compared this way round: a sum with a damaged number could be too large for an int.
            return has_good_sizes && text_x >= 0 && text_y >= 0 && text_x <= w - ds_w * text_scale &&
                   text_y <= h - ds_h * text_scale;
        }
    };

    // Header after the 4-byte magic: version, w, h, text x/y/scale, crest x/y/scale (x256), then 6 check values.
    bool parse(const std::vector<uint8_t>& file, std::array<uint32_t, 6>& signature) {
        constexpr size_t head_size = 4 + sizeof(ArtHeader) + 6 * 4;
        if (file.size() < head_size || std::memcmp(file.data(), "IVT3", 4) != 0) {
            return false;
        }
        ArtHeader header;
        std::memcpy(&header, file.data() + 4, sizeof(header));
        if (!header.is_usable() || file.size() != head_size + static_cast<size_t>(header.w) * header.h * 4) {
            return false;
        }
        w = header.w;
        h = header.h;
        text_x = header.text_x;
        text_y = header.text_y;
        text_scale = header.text_scale;
        crest_x = header.crest_x;
        crest_y = header.crest_y;
        crest_scale = header.crest_scale;
        std::memcpy(signature.data(), file.data() + 4 + sizeof(header), 6 * 4);
        art.resize(static_cast<size_t>(w) * h);
        std::memcpy(art.data(), file.data() + head_size, art.size() * 4);
        for (auto& colour : art) {
            colour &= 0xffffffu;
        }
        frame = art;
        dimmed = art;
        dimmed_fade = title_crest::full;
        find_crest_columns();
        return true;
    }

    // Lower-screen DS pixel under an art pixel (mouse taps on the menu), or false.
    bool to_ds(int art_x, int art_y, int& x, int& y) const {
        if (!valid() || art_x < text_x || art_y < text_y) {
            return false;
        }
        x = (art_x - text_x) / text_scale;
        y = (art_y - text_y) / text_scale;
        return x < ds_w && y < ds_h;
    }

    // Which lower-screen pixels are the game's own lettering/menu/sword/copyright,
    // which row is selected and where its label starts and ends (DS x, end exclusive).
    void classify(const uint32_t* lower, int fade) {
        selected = find_selected_row(lower, fade);
        find_text(lower, fade);
        label_first = title_crest::label_right;
        label_last = title_crest::label_left;
        if (selected >= 0) {
            measure_label();
        }
        if (label_last <= label_first) {
            selected = -1;
        }
    }

    bool in_selected_band(int x, int y) const {
        return selected >= 0 && y >= title_crest::menu_rows[selected][0] && y < title_crest::menu_rows[selected][1] &&
               x >= 60 && x < title_crest::label_right;
    }

    // Shimmer light on both screens (stacked 256 x 384), unlit paper learned as a slowly rising minimum.
    void shimmer(const uint32_t* upper, const uint32_t* lower, int fade) {
        ++ticks;
        const bool is_rise_due = ticks % 8 == 0;
        const bool is_bright_enough = fade >= 192;
        for (int i = 0; i < ds_w * ds_h * 2; ++i) {
            const bool is_lower_screen = i >= ds_w * ds_h;
            const int screen_index = is_lower_screen ? i - ds_w * ds_h : i;
            const uint32_t colour = title_crest::unfade((is_lower_screen ? lower : upper)[screen_index], fade);
            const bool is_selected_band = is_lower_screen && in_selected_band(screen_index % ds_w, screen_index / ds_w);
            const bool is_text = is_lower_screen && text[static_cast<size_t>(screen_index)];
            if (is_rise_due && base_ok[i]) {
                raise_unlit_paper(i);
            }
            if (is_bright_enough && !is_selected_band && !is_text && title_crest::is_crest_paper(colour)) {
                learn_unlit_paper(i, colour);
            }
            measure_light(i, colour, base_ok[i] && !is_selected_band && !is_text);
        }
        sum_areas();
        fill_light_holes();
    }

    void compose(const uint32_t* upper, const uint32_t* lower, int fade) {
        if (!valid()) {
            return;
        }
        if (fade != dimmed_fade) {
            for (size_t i = 0; i < art.size(); ++i) {
                dimmed[i] = title_crest::dim(art[i], fade);
            }
            dimmed_fade = fade;
            frame = dimmed;
        }
        classify(lower, fade);
        shimmer(upper, lower, fade);
        const Area area = changing_area();
        for (int y = area.top; y < area.bottom; ++y) {
            std::memcpy(&frame[static_cast<size_t>(y) * w + area.left], &dimmed[static_cast<size_t>(y) * w + area.left],
                        static_cast<size_t>(area.right - area.left) * 4);
        }
        // 1) the game's shimmer light on the crest (rows interpolated once, then per-column tables)
        const float gain = light_gain * fade / title_crest::full;
        for (int y = area.top; y < area.bottom; ++y) {
            if (find_row_light(y, gain)) {
                add_row_light(y, area);
            }
        }
        // 2) one short soft yellow-green glow behind the selected label, fading just past its last letter
        if (selected >= 0) {
            draw_glow(fade);
        }
        // 3) the game's own lettering, menu, sword and copyright on top
        draw_text(lower);
    }

    // Glow geometry in DS units (anchored to the row and the label's measured width,
    // then mapped with the same transform as the text, so scaling cannot misalign it).
    float glow_alpha(float x, float y) const {
        if (selected < 0) {
            return 0.f;
        }
        const float middle_y = (title_crest::menu_rows[selected][0] + title_crest::menu_rows[selected][1]) * 0.5f;
        const float first = static_cast<float>(label_first);
        const float last = static_cast<float>(label_last);
        const float distance = std::fabs(y - middle_y);
        const float core_x =
            std::clamp((x - (first - 3.f)) / 3.f, 0.f, 1.f) * std::clamp(1.f - (x - (last + 8.f)) / 8.f, 0.f, 1.f);
        const float core_y = distance < 3.f ? 1.f : std::exp(-((distance - 3.f) / 1.6f) * ((distance - 3.f) / 1.6f));
        const float halo_x =
            std::clamp((x - (first - 8.f)) / 6.f, 0.f, 1.f) * std::clamp(1.f - (x - (last + 8.f)) / 16.f, 0.f, 1.f);
        const float halo = halo_x * std::exp(-(distance / 6.f) * (distance / 6.f)) * 0.30f;
        return std::max(core_x * core_y * 0.88f, halo);
    }

    void draw_glow(int fade) {
        const uint32_t color = title_crest::dim(0xecfca0u, fade); // soft yellow-green
        const float middle_y = (title_crest::menu_rows[selected][0] + title_crest::menu_rows[selected][1]) * 0.5f;
        const int left = std::max(0, text_x + (label_first - 8) * text_scale);
        const int right = std::min(w, text_x + (label_last + 25) * text_scale);
        const int top = std::max(0, text_y + static_cast<int>((middle_y - 14.f) * text_scale));
        const int bottom = std::min(h, text_y + static_cast<int>((middle_y + 14.f) * text_scale));
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                const float alpha = glow_alpha((x - text_x + 0.5f) / text_scale, (y - text_y + 0.5f) / text_scale);
                if (alpha <= 0.f) {
                    continue;
                }
                uint32_t& pixel = frame[static_cast<size_t>(y) * w + x];
                uint32_t mixed = 0;
                for (int i = 0; i < 3; ++i) {
                    const int below = title_crest::channel(pixel, i);
                    const int above = title_crest::channel(color, i);
                    mixed |= static_cast<uint32_t>(below + static_cast<int>((above - below) * alpha)) << (8 * i);
                }
                pixel = mixed;
            }
        }
    }

private:
    struct Area {
        int left;
        int top;
        int right;
        int bottom;
    };

    // Which column of the DS screens lies under each column of the art, and how far the art column is past it.
    void find_crest_columns() {
        crest_column.assign(static_cast<size_t>(w), -1);
        crest_column_part.assign(static_cast<size_t>(w), 0.f);
        for (int x = 0; x < w; ++x) {
            const float screen_x = (x * 256.f - crest_x) / crest_scale;
            if (screen_x >= 0.f && screen_x < ds_w - 1) {
                crest_column[static_cast<size_t>(x)] = static_cast<int>(screen_x);
                crest_column_part[static_cast<size_t>(x)] = screen_x - static_cast<int>(screen_x);
            }
        }
    }

    // The menu row with the most orange, or -1.
    static int find_selected_row(const uint32_t* lower, int fade) {
        using namespace title_crest;
        int found = -1;
        int most_orange = 7; // fewer orange pixels are specks
        for (int row = 0; row < 5; ++row) {
            int orange_count = 0;
            for (int y = menu_rows[row][0]; y < menu_rows[row][1]; ++y) {
                for (int x = label_left; x < label_right; ++x) {
                    orange_count += is_orange(unfade(lower[y * ds_w + x], fade));
                }
            }
            if (orange_count > most_orange) {
                most_orange = orange_count;
                found = row;
            }
        }
        return found;
    }

    void find_text(const uint32_t* lower, int fade) {
        using namespace title_crest;
        for (int y = 0; y < ds_h; ++y) {
            for (int x = 0; x < ds_w; ++x) {
                const uint32_t colour = unfade(lower[y * ds_w + x], fade);
                const bool is_copyright = y >= copyright_top && is_copyright_letter(colour);
                const bool is_paper = is_crest_paper(colour) && !is_copyright;
                const bool is_light_mote = is_sparkle(colour) && !in_selected_band(x, y);
                // Column 255 is an edge column, not lettering. (Before v0.4.7 the widescreen modes left it black.)
                text[static_cast<size_t>(y * ds_w + x)] = x < ds_w - 1 && !is_paper && !is_light_mote;
            }
        }
    }

    bool has_text_in_selected_row(int x) const {
        for (int y = title_crest::menu_rows[selected][0]; y < title_crest::menu_rows[selected][1]; ++y) {
            if (text[static_cast<size_t>(y * ds_w + x)]) {
                return true;
            }
        }
        return false;
    }

    // The label: text columns from its first one on, letters at most 4 columns apart. Anything
    // further right in the row (shimmer specks, bits of the old bar) is not drawn.
    void measure_label() {
        using namespace title_crest;
        int x = label_left;
        while (x < label_right && !has_text_in_selected_row(x)) {
            ++x;
        }
        label_first = x;
        for (int gap = 0; x < label_right && gap <= 4; ++x) {
            if (has_text_in_selected_row(x)) {
                label_last = x + 1;
                gap = 0;
            } else {
                ++gap;
            }
        }
        for (int y = menu_rows[selected][0]; y < menu_rows[selected][1]; ++y) {
            for (int after_label = std::max(label_last, label_left); after_label < label_right; ++after_label) {
                text[static_cast<size_t>(y * ds_w + after_label)] = 0;
            }
        }
    }

    // `i`: a pixel of the two stacked screens. The minimum rises slowly, so a wrong dark one does not stay for good.
    void raise_unlit_paper(int i) {
        uint8_t* unlit = &base[static_cast<size_t>(i) * 3];
        for (int channel = 0; channel < 3; ++channel) {
            unlit[channel] = static_cast<uint8_t>(std::min(255, unlit[channel] + 1));
        }
    }

    void learn_unlit_paper(int i, uint32_t colour) {
        uint8_t* unlit = &base[static_cast<size_t>(i) * 3];
        for (int channel = 0; channel < 3; ++channel) {
            const int value = title_crest::channel(colour, channel);
            unlit[channel] = static_cast<uint8_t>(base_ok[i] ? std::min<int>(unlit[channel], value) : value);
        }
        base_ok[i] = 1;
    }

    // The light is what the pixel has more than its unlit paper.
    void measure_light(int i, uint32_t colour, bool is_known) {
        const uint8_t* unlit = &base[static_cast<size_t>(i) * 3];
        light_known[static_cast<size_t>(i)] = is_known;
        for (int channel = 0; channel < 3; ++channel) {
            const int more = std::max(0, title_crest::channel(colour, channel) - unlit[channel]);
            light[static_cast<size_t>(i) * 3 + channel] = is_known ? static_cast<float>(more) : 0.f;
        }
    }

    // Sums over the area from the upper left corner to x, y: the light of the three channels, then the count of pixels
    // whose light is known.
    float& area_sum(int x, int y, int part) { return area_sums[(static_cast<size_t>(y) * (ds_w + 1) + x) * 4 + part]; }

    void sum_areas() {
        for (int y = 0; y < ds_h * 2; ++y) {
            for (int x = 0; x < ds_w; ++x) {
                const size_t i = static_cast<size_t>(y * ds_w + x);
                for (int part = 0; part < 4; ++part) {
                    const float value = part < 3 ? light[i * 3 + part] : static_cast<float>(light_known[i]);
                    area_sum(x + 1, y + 1, part) =
                        value + area_sum(x, y + 1, part) + area_sum(x + 1, y, part) - area_sum(x, y, part);
                }
            }
        }
    }

    // Holes (letters, the selected row) take the average light around them.
    void fill_light_holes() {
        constexpr int radius = 10;
        for (int y = 0; y < ds_h * 2; ++y) {
            for (int x = 0; x < ds_w; ++x) {
                const size_t i = static_cast<size_t>(y * ds_w + x);
                if (light_known[i]) {
                    continue;
                }
                const int left = std::max(0, x - radius);
                const int right = std::min(ds_w, x + radius + 1);
                const int top = std::max(0, y - radius);
                const int bottom = std::min(ds_h * 2, y + radius + 1);
                const auto sum = [&](int part) {
                    return area_sum(right, bottom, part) - area_sum(left, bottom, part) - area_sum(right, top, part) +
                           area_sum(left, top, part);
                };
                const float known_pixels = sum(3);
                for (int channel = 0; channel < 3; ++channel) {
                    light[i * 3 + channel] = known_pixels > 0.5f ? sum(channel) / known_pixels : 0.f;
                }
            }
        }
    }

    // Area this frame can touch: the crest over the stacked screens and the text block.
    Area changing_area() const {
        const float scale = crest_scale / 256.f;
        const float crest_left = crest_x / 256.f;
        const float crest_top = crest_y / 256.f;
        const int crest_right = static_cast<int>(crest_left + ds_w * scale) + 2;
        const int crest_bottom = static_cast<int>(crest_top + 2 * ds_h * scale) + 2;
        return {std::max(0, std::min(static_cast<int>(crest_left), text_x)),
                std::max(0, std::min(static_cast<int>(crest_top), text_y)),
                std::min(w, std::max(crest_right, text_x + ds_w * text_scale)),
                std::min(h, std::max(crest_bottom, text_y + ds_h * text_scale))};
    }

    // The light of one art row, still in DS columns: between two rows of the DS screens. False: none to see.
    bool find_row_light(int y, float gain) {
        const float screen_y = (y - crest_y / 256.f) / (crest_scale / 256.f);
        if (screen_y < 0.f || screen_y >= 2 * ds_h - 1) {
            return false;
        }
        const int screen_row = static_cast<int>(screen_y);
        const float row_part = screen_y - screen_row;
        const float* upper_light = &light[static_cast<size_t>(screen_row) * ds_w * 3];
        const float* lower_light = upper_light + ds_w * 3;
        bool has_light = false;
        for (int i = 0; i < ds_w * 3; ++i) {
            const float value = (upper_light[i] + (lower_light[i] - upper_light[i]) * row_part) * gain;
            row_light[static_cast<size_t>(i)] = value;
            has_light |= value >= 0.5f;
        }
        return has_light;
    }

    void add_row_light(int y, const Area& area) {
        uint32_t* out = &frame[static_cast<size_t>(y) * w];
        for (int x = area.left; x < area.right; ++x) {
            const int screen_column = crest_column[static_cast<size_t>(x)];
            if (screen_column < 0) {
                continue;
            }
            const float column_part = crest_column_part[static_cast<size_t>(x)];
            const float* lights = &row_light[static_cast<size_t>(screen_column) * 3];
            uint32_t lit = 0;
            for (int channel = 0; channel < 3; ++channel) {
                const float here = lights[channel];
                const float next = lights[channel + 3];
                const int more = static_cast<int>(here + (next - here) * column_part);
                lit |= static_cast<uint32_t>(std::min(255, title_crest::channel(out[x], channel) + more))
                       << (8 * channel);
            }
            out[x] = lit;
        }
    }

    // Each DS pixel of the game's text as a block of text_scale pixels.
    void draw_text(const uint32_t* lower) {
        for (int y = 0; y < ds_h; ++y) {
            for (int x = 0; x < ds_w; ++x) {
                if (!text[static_cast<size_t>(y * ds_w + x)]) {
                    continue;
                }
                const uint32_t colour = lower[y * ds_w + x] & 0xffffffu;
                for (int row = 0; row < text_scale; ++row) {
                    const size_t start = static_cast<size_t>(text_y + y * text_scale + row) * w;
                    std::fill_n(&frame[start + text_x + x * text_scale], text_scale, colour);
                }
            }
        }
    }
};

struct TitleCrest {
    std::array<uint32_t, 6> signature{};
    int fade = 0;
    TitleWide wide;     // the art (valid() when loaded)
    bool shown = false; // title recognised on the last presented frame
    int missed = 0;

    bool loaded() const { return wide.valid(); }

    // An "IVT3" file of tools/make_title_skin.py (TitleWide::parse). With any other file the game's own title stays.
    bool load_bytes(const std::vector<uint8_t>& file) {
        wide = TitleWide{};
        return wide.parse(file, signature);
    }

    // The file that IVALICE_DEV_TITLE_SKIN names (UTF-8 on Linux/SteamOS).
    void load() {
        FILE* input = nullptr;
#ifdef _WIN32
        wchar_t name[32768]{};
        size_t length = 0;
        if (_wgetenv_s(&length, name, 32768, L"IVALICE_DEV_TITLE_SKIN") || length < 2) {
            return;
        }
        if (_wfopen_s(&input, name, L"rb")) {
            return;
        }
#else
        const char* name = std::getenv("IVALICE_DEV_TITLE_SKIN");
        if (!name || !name[0] || !name[1]) {
            return;
        }
        input = std::fopen(name, "rb");
#endif
        if (!input) {
            return;
        }
        constexpr size_t max_size = 64u << 20;
        std::vector<uint8_t> file;
        uint8_t chunk[65536];
        size_t count = 0;
        while ((count = std::fread(chunk, 1, sizeof(chunk), input)) > 0 && file.size() < max_size) {
            file.insert(file.end(), chunk, chunk + count);
        }
        std::fclose(input);
        load_bytes(file);
    }

    bool matches(const uint32_t* lower) {
        if (!loaded()) {
            return false;
        }
        fade = title_crest::level(lower, signature);
        return fade > 0;
    }

    // Once per game frame: recognise the title and compose the frame.
    bool present(const uint32_t* upper, const uint32_t* lower) {
        shown = matches(lower);
        if (wide.valid()) {
            if (shown) {
                missed = 0;
                wide.compose(upper, lower, fade);
            } else if (++missed > 30) {
                wide.reset(); // another screen: learn the paper again next time
            }
        }
        return shown;
    }
};
