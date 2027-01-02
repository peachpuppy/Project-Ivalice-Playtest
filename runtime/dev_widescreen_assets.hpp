#pragma once
// The private file with the player's own assets: law names, font, icons, portraits and the parts of our pages. Setup
// makes it from the player's cartridge dump (tools/make_widescreen_assets.py, "IVWA"); nothing of it is in this
// repository. Without it, or when anything does not check out, ok() is false and the viewer keeps the game's picture.
// Texts stay in the game's encoding (dev_law_text.hpp).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "dev_game_font.hpp"
#include "dev_game_language.hpp"
#include "dev_game_words.hpp"
#include "dev_jobs_portrait.hpp"
#include "dev_judge_picture.hpp"
#include "dev_window_shop.hpp"

namespace viewer_law {

using viewer_shop::Ram;

constexpr int forbidden_count = 72;
constexpr int privilege_count = 65;

// One section of the file: four letters, its size and its bytes.
struct FileSection {
    const uint8_t* tag = nullptr;
    const uint8_t* bytes = nullptr;
    size_t size = 0;

    bool is(const char* name) const { return std::memcmp(tag, name, 4) == 0; }

    // The same kind of section exists for each language; its last letter is the language's number.
    bool is_kind(const char* name) const { return std::memcmp(tag, name, 3) == 0; }

    bool is_spanish() const { return tag[3] == '2'; }

    bool is_french() const { return tag[3] == '3'; }
};

inline unsigned read_file_u16(const uint8_t* bytes) {
    return static_cast<unsigned>(bytes[0] | bytes[1] << 8);
}

inline size_t read_file_u32(const uint8_t* bytes) {
    return read_file_u16(bytes) | static_cast<size_t>(read_file_u16(bytes + 2)) << 16;
}

// Adds the texts of a section: their number, then each with its length in front. False: the section is too short.
inline bool add_texts(const FileSection& section, std::vector<std::string>& texts) {
    if (section.size < 2) {
        return true;
    }
    const unsigned count = read_file_u16(section.bytes);
    size_t at = 2;
    for (unsigned i = 0; i < count; ++i) {
        if (at + 2 > section.size) {
            return false;
        }
        const size_t length = read_file_u16(section.bytes + at);
        at += 2;
        if (at + length > section.size) {
            return false;
        }
        texts.emplace_back(reinterpret_cast<const char*>(section.bytes + at), length);
        at += length;
    }
    return true;
}

// The sections that only work together, such as a picture and its palette. Each is known by its four letters.
struct PictureSections {
    FileSection icons;
    FileSection icon_palette;
    FileSection art_tiles;
    FileSection art_palette;
    FileSection background_tiles;
    FileSection background_map;
    FileSection background_palette;
    FileSection font_glyphs;
    FileSection font_letters;
    FileSection font_widths;
    FileSection judge_tiles;
    FileSection judge_palette;

    void keep(const FileSection& section) {
        const std::pair<const char*, FileSection*> places[] = {
            {"ICON", &icons},
            {"ICPL", &icon_palette},
            {"UIOB", &art_tiles},
            {"UIOP", &art_palette},
            {"UIBT", &background_tiles},
            {"UIBM", &background_map},
            {"UIBP", &background_palette},
            {"FNTI", &font_glyphs},
            {"FNTC", &font_letters},
            {"FNTW", &font_widths},
            {"JDGB", &judge_tiles},
            {"JDGP", &judge_palette},
        };
        for (const auto& [name, place] : places) {
            if (section.is(name)) {
                *place = section;
            }
        }
    }
};

// One other language's lines in the asset file (sections 'LAF2', 'LAP2', 'LBL2', 'EQF2' for Spanish, ..3 for French:
// the game's own language numbers). Optional: a file without them keeps the English lines.
struct Translation {
    std::vector<std::string> forbidden;
    std::vector<std::string> privilege;
    std::vector<std::string> effects;
    std::vector<std::string> labels; // the header's two words, already panel text
    // 'MVP2' / 'MVP3': the Unit Info page's plate in this language (dev_unit_monument.hpp)
    std::vector<uint8_t> mvp_plate;
    // 'UIW2' / 'UIW3': its headings and passive badge (viewer_shop::PageArt::show_words)
    std::vector<uint8_t> page_words;

    bool laws_ok() const {
        return static_cast<int>(forbidden.size()) == forbidden_count &&
               static_cast<int>(privilege.size()) == privilege_count && labels.size() == 2;
    }
};

// A full, unobstructed Clan Home background from Setup. The same sheet backs several unrelated pages.
class MenuWood {
public:
    const uint32_t* data() const { return pixels.empty() ? nullptr : pixels.data(); }

    void read(const FileSection& section) {
        constexpr size_t colours = 256;
        constexpr size_t palette_size = colours * sizeof(uint16_t);
        constexpr size_t area = 256 * 192;
        if (section.size != palette_size + area) {
            pixels.clear();
            return;
        }
        uint32_t palette[colours];
        for (size_t i = 0; i < colours; ++i) {
            const unsigned colour = read_file_u16(section.bytes + i * sizeof(uint16_t));
            palette[i] = channel(colour) << 16 | channel(colour >> 5) << 8 | channel(colour >> 10);
        }
        pixels.resize(area);
        for (size_t i = 0; i < area; ++i) {
            pixels[i] = palette[section.bytes[palette_size + i]];
        }
    }

private:
    std::vector<uint32_t> pixels;

    // This is a 3D texture, unlike the item icons. The renderer expands five bits to six first.
    static uint32_t channel(unsigned value) {
        const unsigned five = value & 31u;
        const unsigned six = five ? (five << 1) | 1u : 0u;
        return (six << 2) | (six >> 4);
    }
};

struct Assets {
    MenuWood menu_wood; // 'WOOD' (optional since v0.4.11)
    viewer_jobs_portrait::Catalog jobs_portraits;
    std::vector<std::string> forbidden;
    std::vector<std::string> privilege;
    Translation spanish;
    Translation french;
    Font font;
    JudgeArt judge;                      // v0.4 Judge card (optional: older files have neither)
    viewer_shop::ItemIcons icons;        // 'ICON' + 'ICPL' (optional: older files have none)
    viewer_shop::PageArt page_art;       // 'UIOB' + 'UIOP': the Unit Info page's sprites (optional)
    viewer_shop::PageBackground page_bg; // 'UIBT' + 'UIBM' + 'UIBP': its background layer (optional, v0.4.3)
    viewer_words::Store words;           // the fixed words of our pages: 'WRD2' / 'WRD3', or read from the running game
    std::vector<std::string> effects;    // 'EQFX': the equipment effect lines (optional; effect n = effects[n-1])

    bool ok() const {
        return static_cast<int>(forbidden.size()) == forbidden_count &&
               static_cast<int>(privilege.size()) == privilege_count;
    }

    const Translation* translation(dev_game_language::Language language) const {
        return language == dev_game_language::Language::spanish  ? &spanish
               : language == dev_game_language::Language::french ? &french
                                                                 : nullptr;
    }

    // Once for each picture, before a page of ours is drawn: the fixed words and the word pictures in the game's
    // language.
    dev_game_language::Language pictures = dev_game_language::Language::english; // the language page_art has them in

    void follow(const Ram& ram) {
        words.update(ram);
        const auto now = dev_game_language::read(ram.p);
        if (now == pictures) {
            return;
        }
        pictures = now;
        const Translation* translated = translation(now);
        page_art.show_words(translated ? translated->page_words : std::vector<uint8_t>{});
    }

    // The effect lines in the game's language, English where the file has no others; null = none at all.
    const std::vector<std::string>* effect_lines(dev_game_language::Language language) const {
        const Translation* translated = translation(language);
        if (translated && !translated->effects.empty() && translated->effects.size() == effects.size()) {
            return &translated->effects;
        }
        return effects.empty() ? nullptr : &effects;
    }

    void clear() {
        spanish = Translation{};
        french = Translation{};
        words = viewer_words::Store{};
        forbidden.clear();
        privilege.clear();
        effects.clear();
        icons = viewer_shop::ItemIcons{};
        page_art = viewer_shop::PageArt{};
        page_bg = viewer_shop::PageBackground{};
        font = Font{};
        judge = JudgeArt{};
        jobs_portraits = {};
        menu_wood = {};
        pictures = dev_game_language::Language::english;
    }

    // Reads the whole file. What came before a broken section stays; pictures and font need the file to its end.
    bool parse(const uint8_t* file, size_t file_size) {
        clear();
        constexpr size_t head_size = 8; // of the file, and of each section
        if (!file || file_size < head_size || std::memcmp(file, "IVWA", 4) != 0 || read_file_u16(file + 4) != 1) {
            return false;
        }
        const unsigned section_count = read_file_u16(file + 6);
        PictureSections picture_sections;
        size_t at = head_size;
        for (unsigned i = 0; i < section_count && at + head_size <= file_size; ++i) {
            const FileSection section{file + at, file + at + head_size, read_file_u32(file + at + 4)};
            at += head_size + section.size;
            if (at > file_size || !take(section)) {
                return false;
            }
            picture_sections.keep(section);
        }
        set_pictures(picture_sections);
        return ok();
    }

    bool load(const char* path) {
        if (!path || !*path) {
            return false;
        }
        FILE* file = nullptr;
#ifdef _WIN32
        if (fopen_s(&file, path, "rb")) {
            file = nullptr;
        }
#else
        file = std::fopen(path, "rb");
#endif
        if (!file) {
            return false;
        }
        std::vector<uint8_t> data;
        uint8_t chunk[4096];
        size_t count;
        while ((count = std::fread(chunk, 1, sizeof chunk, file)) > 0) {
            if (data.size() + count > (4u << 20)) {
                std::fclose(file);
                return false;
            }
            data.insert(data.end(), chunk, chunk + count);
        }
        std::fclose(file);
        return parse(data.data(), data.size());
    }

private:
    // A section that stands for itself. False: its texts are cut short.
    bool take(const FileSection& section) {
        if (section.is("WOOD")) {
            menu_wood.read(section);
        }
        if (section.is("FACE")) {
            jobs_portraits.set(section.bytes, section.size);
        }
        if (section.is_spanish() || section.is_french()) {
            Translation& translated = section.is_spanish() ? spanish : french;
            if (section.is_kind("MVP")) {
                translated.mvp_plate.assign(section.bytes, section.bytes + section.size);
            }
            if (section.is_kind("UIW")) {
                translated.page_words.assign(section.bytes, section.bytes + section.size);
            }
        }
        std::vector<std::string>* texts = texts_of(section);
        return !texts || add_texts(section, *texts);
    }

    // Where the texts of this section belong; null: it has none.
    std::vector<std::string>* texts_of(const FileSection& section) {
        if (section.is("LAWF")) {
            return &forbidden;
        }
        if (section.is("LAWP")) {
            return &privilege;
        }
        if (section.is("EQFX")) {
            return &effects;
        }
        if (!section.is_spanish() && !section.is_french()) {
            return nullptr;
        }
        Translation& translated = section.is_spanish() ? spanish : french;
        if (section.is_kind("LAF")) {
            return &translated.forbidden;
        }
        if (section.is_kind("LAP")) {
            return &translated.privilege;
        }
        if (section.is_kind("LBL")) {
            return &translated.labels;
        }
        if (section.is_kind("EQF")) {
            return &translated.effects;
        }
        if (section.is_kind("WRD")) {
            return section.is_spanish() ? &words.spanish_file : &words.french_file;
        }
        return nullptr;
    }

    void set_pictures(const PictureSections& from) {
        if (from.icons.bytes && from.icon_palette.bytes) {
            icons.set(from.icons.bytes, from.icons.size, from.icon_palette.bytes, from.icon_palette.size);
        }
        if (from.art_tiles.bytes && from.art_palette.bytes) {
            page_art.set(from.art_tiles.bytes, from.art_tiles.size, from.art_palette.bytes, from.art_palette.size);
        }
        if (from.background_tiles.bytes && from.background_map.bytes && from.background_palette.bytes) {
            page_bg.set(from.background_tiles.bytes, from.background_tiles.size, from.background_map.bytes,
                        from.background_map.size, from.background_palette.bytes, from.background_palette.size);
        }
        if (from.font_glyphs.bytes && from.font_letters.bytes && from.font_widths.bytes) {
            font.set(from.font_glyphs.bytes, from.font_glyphs.size, from.font_letters.bytes, from.font_letters.size,
                     from.font_widths.bytes, from.font_widths.size);
        }
        if (from.judge_tiles.bytes && from.judge_palette.bytes) {
            judge.set(from.judge_tiles.bytes, from.judge_tiles.size, from.judge_palette.bytes, from.judge_palette.size);
        }
    }
};

} // namespace viewer_law
