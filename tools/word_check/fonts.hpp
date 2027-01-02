#pragma once
// The fonts for word_reader.hpp. No game font stands in this project: the game's own letters come from the asset file
// that Setup makes from the player's cartridge file (tools/make_widescreen_assets.py), and the letters of headings and
// numbers, which the game has only as pictures, from a private text file.
#include "word_reader.hpp"
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>

namespace word_check {

inline std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
inline uint32_t number_at(const std::string& data, size_t at, int bytes) {
    uint32_t value = 0;
    for (int i = 0; i < bytes && at + i < data.size(); ++i) {
        value |= static_cast<uint32_t>(static_cast<uint8_t>(data[at + i])) << 8 * i;
    }
    return value;
}
// One part of the asset file; empty when it is not there.
inline std::string asset(const std::string& file, const char* tag) {
    if (file.compare(0, 4, "IVWA") != 0) return "";
    size_t at = 8;
    for (uint32_t left = number_at(file, 6, 2); left > 0 && at + 8 <= file.size(); --left) {
        const uint32_t length = number_at(file, at + 4, 4);
        if (file.compare(at, 4, tag) == 0) return file.substr(at + 8, length);
        at += 8 + length;
    }
    return "";
}
inline std::vector<std::string> split_letters(const std::string& utf8) {
    std::vector<std::string> letters;
    for (const char c : utf8) {
        const bool continues = (static_cast<uint8_t>(c) & 0xc0) == 0x80;
        if (continues && !letters.empty()) letters.back() += c;
        else letters.push_back(std::string(1, c));
    }
    return letters;
}
// The game's text font. The layout is described in tools/make_widescreen_assets.py.
inline Font game_font(const std::string& asset_file) {
    const std::string image = asset(asset_file, "FNTI"), widths = asset(asset_file, "FNTW");
    std::string table = asset(asset_file, "FNTC");
    if (table.compare(0, 3, "\xEF\xBB\xBF") == 0) table.erase(0, 3);
    Font font;
    font.name = "text";
    const std::vector<std::string> names = split_letters(table);
    const size_t count = std::min<size_t>(number_at(image, 0, 2), names.size());
    constexpr uint32_t ink = 3;
    for (size_t i = 0; i < count; ++i) {
        const size_t at = number_at(image, 2 + 4 * i, 4);
        const int size = static_cast<int>(number_at(image, at, 1));
        const int top = static_cast<int>(number_at(image, at + 1, 1) >> 4);
        const int advance = static_cast<int>(number_at(widths, 2 + i, 1));
        std::vector<std::string> rows;
        for (int row = 0; row < (size - 4) / 4; ++row) {
            const uint32_t pixels = number_at(image, at + 4 + 4 * row, 4);
            std::string cells;
            for (int x = 0; x < 16; ++x) cells += (pixels >> 2 * x & 3) == ink ? '#' : '.';
            rows.push_back(cells.substr(0, std::max(advance, static_cast<int>(cells.rfind('#') + 1))));
        }
        if (names[i] == " ") font.space = advance;
        else font.letters.push_back(make_letter(names[i], rows, advance, top));
    }
    return font;
}
// Letters as text: "name NAME", "space 3", then for each letter "letter X ADVANCE TOP" and its rows of # and dots.
inline std::vector<Font> fonts_from_text(const std::string& text) {
    std::vector<Font> fonts;
    std::istringstream in(text);
    std::string line, letter;
    int advance = 0, top = 0;
    std::vector<std::string> rows;
    const auto finish = [&] {
        if (!rows.empty() && !fonts.empty()) fonts.back().letters.push_back(make_letter(letter, rows, advance, top));
        rows.clear();
    };
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string first;
        words >> first;
        if (first == "name") {
            finish();
            fonts.emplace_back();
            words >> fonts.back().name;
        } else if (first == "space" && !fonts.empty()) {
            words >> fonts.back().space;
        } else if (first == "letter") {
            finish();
            words >> letter >> advance >> top;
        } else if (!first.empty()) {
            rows.push_back(first);
        }
    }
    finish();
    return fonts;
}

} // namespace word_check
