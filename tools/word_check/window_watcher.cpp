// Loaded into the Linux game for tests only (LD_PRELOAD), without changing the game. At every Nth picture of the
// window it reads the words on both DS screens and in the 16:9 picture and writes down the words that stay missing
// there. play_jobs.py starts the game with it and explains the settings (WORD_CHECK_...).
//
//   SAMPLE frame                                  a moment that was looked at and has other words than the one before
//   TEXT screen x y scale font colour text        a line of letters in it; screen: top, low or wide
//   HEADING screen key                            a word in it that the game has only as a picture: its letters' shapes
//   MISSING frame picture screen x y key | line   a word that has now been away for long enough
//   GONE first last screen key | line             the same word when it is back or has left the DS screens
//   SHAPE count frame screen x y rows             lettering that no font knows, at the end (for new letters)
#include "dev_window_shop.hpp"
#include "fonts.hpp"
#include "lettering.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <dlfcn.h>
#include <link.h>
#include <memory>

namespace {
using namespace word_check;
constexpr int ds_width = 256, ds_height = 192;
constexpr uint32_t rgb888 = 0x16161804u; // SDL_PIXELFORMAT_RGB888

template <class Function> Function real(const char* name) {
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}
std::string setting(const char* name, const char* otherwise = "") {
    const char* value = std::getenv(name);
    return value && *value ? value : otherwise;
}
bool in_game() {
    static const bool yes = std::strncmp(program_invocation_short_name, "ivalice_dev_boo", 15) == 0;
    return yes;
}

unsigned long long completed_frame = 0;

Font panel_font() { // the small letters that our own panels use
    Font font;
    font.name = "panel";
    font.space = 4;
    for (const viewer_shop::Glyph& glyph : viewer_shop::glyphs) {
        if (glyph.c == ' ' || static_cast<unsigned char>(glyph.c) < 32) continue;
        std::vector<std::string> rows;
        for (const char* row : glyph.row) rows.push_back(row ? row : "");
        font.letters.push_back(make_letter(std::string(1, glyph.c), rows, viewer_shop::glyph_w(&glyph) + 1));
    }
    return font;
}

class Watcher {
public:
    Watcher() : tracker(std::stol(setting("WORD_CHECK_SETTLE", "60")), 40) {
        out = std::fopen(setting("WORD_CHECK_OUT", "/dev/null").c_str(), "w");
        folder = setting("WORD_CHECK_PICTURES");
        every = std::stol(setting("WORD_CHECK_EVERY", "20"));
        max_pictures = std::stol(setting("WORD_CHECK_MAX_PICTURES", "150"));
        std::vector<Font> fonts{game_font(read_file(setting("IVALICE_DEV_WIDE_ASSETS")))};
        for (Font& font : fonts_from_text(read_file(setting("WORD_CHECK_LETTERS")))) fonts.push_back(std::move(font));
        ds_reader = std::make_unique<Reader>(fonts);
        fonts.push_back(panel_font());
        wide_reader = std::make_unique<Reader>(fonts);
        std::istringstream list(setting("WORD_CHECK_SHOTS"));
        for (std::string part; std::getline(list, part, ',');) shots.insert(std::stol(part));
        // In a window of 1920x1080: our own pages, the world map, the battle, its panel, and both DS screens side by
        // side.
        std::istringstream factors(setting("WORD_CHECK_SCALES", "5 5.333 5.625 3.23 3.75"));
        for (double factor = 0; factors >> factor;) scales.push_back(factor);
        // The picture memory of the DS screens: a function of the game that its symbol table names.
        const auto first_program = [](dl_phdr_info* info, size_t, void* result) {
            *static_cast<uintptr_t*>(result) = info->dlpi_addr;
            return 1;
        };
        dl_iterate_phdr(first_program, &base);
        const uintptr_t offset = std::stoull(setting("WORD_CHECK_SCREEN_AT", "0"), nullptr, 16);
        screen = reinterpret_cast<const uint32_t* (*)(unsigned)>(base + offset);
        std::fprintf(out, "FONTS %zu letters of the game\n", fonts[0].letters.size());
    }
    ~Watcher() {
        tracker.finish();
        write_finished();
        write_shapes();
        std::fclose(out);
    }
    // Only every Nth picture is drawn and looked at; drawing takes much longer than playing.
    bool wants_next() const {
        const bool wants_shot = !shots.empty() && static_cast<long>(completed_frame) + 1 >= *shots.begin();
        return (shown + 1) % every == 0 || wants_shot;
    }
    void window_picture(const uint32_t* pixels, int width, int height) {
        const Picture ds[2] = {{screen(0), ds_width, ds_height}, {screen(1), ds_width, ds_height}};
        const Picture wide{pixels, width, height};
        const long frame = static_cast<long>(completed_frame);
        if (!ds[0].pixels || !ds[1].pixels) return;
        while (!shots.empty() && *shots.begin() <= frame) {
            save(ds, wide, frame, {}, "shot");
            shots.erase(shots.begin());
        }
        std::vector<Word> words[2];
        std::vector<std::vector<Shape>> lettering[2];
        WideWords in_wide;
        std::string text;
        for (int i = 0; i < 2; ++i) {
            std::vector<Line> known;
            for (const Line& line : ds_reader->read(ds[i], 1)) {
                note(text, i ? "low" : "top", 1, line);
                for (Word& word : words_to_find(line)) words[i].push_back(word);
                known.push_back(line);
            }
            const std::vector<Shape> unknown = shape_finder.find(ds[i], known);
            count_shapes(unknown, i, frame);
            lettering[i] = rows_of_shapes(unknown);
            for (const std::vector<Shape>& row : lettering[i]) {
                text += std::string("HEADING ") + screen_name(i) + " " + word_of(row).key + "\n";
            }
        }
        read_window(wide, words, in_wide, text);
        if (text != last_text) std::fprintf(out, "SAMPLE %ld\n%s", frame, text.c_str());
        last_text = text;
        std::vector<Finding> fresh = tracker.look(frame, words, in_wide);
        LetteringSearch search(wide, scales);
        for (int i = 0; i < 2; ++i) {
            for (const std::vector<Shape>& row : lettering[i]) {
                tracker.see(frame, i, word_of(row), search.has(row), fresh);
            }
        }
        if (!fresh.empty()) {
            const std::string name = save(ds, wide, frame, fresh, "missing");
            for (const Finding& f : fresh) {
                std::fprintf(out, "MISSING %ld %s %s %d %d %s | %s\n", frame, name.c_str(), screen_name(f.screen),
                             f.word.x, f.word.y, f.word.key.c_str(), f.word.line.c_str());
            }
        }
        write_finished();
        std::fflush(out);
    }
    long shown = 0;

private:
    // A page has one or two sizes of letters. The other sizes are read only while a word has not been found, and not
    // for a word that is known to be missing: reading the large picture is the slowest step.
    void read_window(const Picture& wide, const std::vector<Word> (&words)[2], WideWords& in_wide, std::string& text) {
        const auto is_done = [&](int screen) {
            const auto& of_one_screen = words[screen];
            return std::all_of(of_one_screen.begin(), of_one_screen.end(),
                               [&](const Word& word) { return tracker.is_missing(screen, word) || in_wide.has(word); });
        };
        for (size_t i = 0; i < scales.size(); ++i) {
            for (const Line& line : wide_reader->read(wide, scales[i])) {
                note(text, "wide", scales[i], line);
                in_wide.add(line);
            }
            if (!is_done(0) || !is_done(1)) continue;
            // The next look begins with this size.
            std::rotate(scales.begin(), scales.begin() + i, scales.begin() + i + 1);
            return;
        }
    }
    static const char* screen_name(int number) { return number ? "low" : "top"; }
    static void note(std::string& text, const char* where, double scale, const Line& line) {
        char head[160];
        std::snprintf(head, sizeof head, "TEXT %s %d %d %g %s %06x ", where, line.x, line.y, scale, line.font.c_str(),
                      line.colour & 0xffffff);
        text += head + line.text + "\n";
    }
    void write_finished() {
        for (const Finding& f : tracker.finished) {
            std::fprintf(out, "GONE %ld %ld %s %s | %s\n", f.first, f.last, screen_name(f.screen), f.word.key.c_str(),
                         f.word.line.c_str());
        }
        tracker.finished.clear();
    }
    // Both DS screens at twice their size beside the window's picture, the missing words in red boxes.
    std::string save(const Picture (&ds)[2], const Picture& wide, long frame, const std::vector<Finding>& marks,
                     const char* kind) {
        if (folder.empty() || saved >= max_pictures) return "-";
        ++saved;
        constexpr int enlarge = 2, gap = 8;
        const int left = ds_width * enlarge + gap, ds_bottom = 2 * ds_height * enlarge + gap;
        const int width = left + wide.width, height = std::max(ds_bottom, wide.height);
        std::vector<uint32_t> sheet(static_cast<size_t>(width) * height, 0x5a005a);
        const auto put = [&](int x, int y, uint32_t colour) {
            const bool is_inside = x >= 0 && y >= 0 && x < width && y < height;
            if (is_inside) sheet[static_cast<size_t>(y) * width + x] = colour & 0xffffff;
        };
        for (int i = 0; i < 2; ++i) {
            const int below = i * (ds_height * enlarge + gap);
            for (int y = 0; y < ds_height * enlarge; ++y) {
                for (int x = 0; x < ds_width * enlarge; ++x) put(x, y + below, ds[i].at(x / enlarge, y / enlarge));
            }
        }
        for (int y = 0; y < wide.height; ++y) {
            for (int x = 0; x < wide.width; ++x) put(left + x, y, wide.at(x, y));
        }
        for (const Finding& f : marks) {
            const int x0 = f.word.x * enlarge - 3, x1 = f.word.right * enlarge + 2;
            const int below = f.screen * (ds_height * enlarge + gap);
            const int y0 = f.word.y * enlarge - 2 + below, y1 = f.word.bottom * enlarge + 3 + below;
            for (int thick = 0; thick < 2; ++thick) {
                for (int x = x0; x <= x1; ++x) put(x, y0 - thick, 0xff0000), put(x, y1 + thick, 0xff0000);
                for (int y = y0; y <= y1; ++y) put(x0 - thick, y, 0xff0000), put(x1 + thick, y, 0xff0000);
            }
        }
        const std::string name = std::string(kind) + "-" + std::to_string(frame);
        write_bmp(folder + "/" + name + ".bmp", sheet, width, height);
        return name;
    }
    static void write_bmp(const std::string& path, const std::vector<uint32_t>& pixels, int width, int height) {
        const auto four = [](std::string& bytes, uint32_t value) {
            for (int i = 0; i < 4; ++i) bytes += static_cast<char>(value >> 8 * i & 255);
        };
        std::string head = "BM";
        four(head, static_cast<uint32_t>(54 + pixels.size() * 4));
        four(head, 0), four(head, 54), four(head, 40);
        four(head, static_cast<uint32_t>(width)), four(head, static_cast<uint32_t>(-height));
        four(head, 1 | 32 << 16); // one plane, 32 bits
        for (int i = 0; i < 6; ++i) four(head, 0);
        std::ofstream file(path, std::ios::binary);
        file << head;
        file.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * 4));
    }

    // Every unknown shape with its number of moments, to find digits that the letter file does not have yet.
    struct Seen {
        long count = 0, frame = 0;
        int screen = 0, x = 0, y = 0;
    };
    void count_shapes(const std::vector<Shape>& shapes, int screen_number, long frame) {
        if (setting("WORD_CHECK_SHAPES").empty()) return;
        for (const Shape& shape : shapes) {
            Seen& seen = seen_shapes[shape.letter.text];
            if (!seen.count++) seen = {1, frame, screen_number, shape.x, shape.y};
        }
    }
    void write_shapes() {
        for (const auto& [rows, shape] : seen_shapes) {
            std::fprintf(out, "SHAPE %ld %ld %s %d %d %s\n", shape.count, shape.frame, screen_name(shape.screen),
                         shape.x, shape.y, rows.c_str());
        }
    }

    std::FILE* out = nullptr;
    std::string folder, last_text;
    long every = 12, max_pictures = 150, saved = 0;
    std::vector<double> scales;
    std::set<long> shots;
    std::unique_ptr<Reader> ds_reader, wide_reader;
    Tracker tracker;
    std::map<std::string, Seen> seen_shapes;
    ShapeFinder shape_finder;
    uintptr_t base = 0;
    const uint32_t* (*screen)(unsigned) = nullptr;
};

Watcher& watcher() {
    static Watcher one;
    return one;
}
bool draws_now() { return watcher().wants_next(); }
} // namespace

struct SDL_Renderer;
struct SDL_Texture;
struct SDL_Rect;
struct SDL_Window;

extern "C" {
// The game tells the number of each picture only in its log.
int __fprintf_chk(FILE* file, int, const char* format, ...) {
    va_list values, copy;
    va_start(values, format);
    va_copy(copy, values);
    if (std::strncmp(format, "DEV_SCREEN_HASH frame=", 22) == 0) completed_frame = va_arg(copy, unsigned long long);
    va_end(copy);
    const int written = std::vfprintf(file, format, values);
    va_end(values);
    return written;
}
// The game does not wait for the clock, so it plays as fast as it can. Its starter (Python) waits as always.
int nanosleep(const timespec* time, timespec* rest) {
    static const auto wait = real<int (*)(const timespec*, timespec*)>("nanosleep");
    return in_game() ? 0 : wait(time, rest);
}
int clock_nanosleep(clockid_t clock, int flags, const timespec* time, timespec* rest) {
    static const auto wait = real<int (*)(clockid_t, int, const timespec*, timespec*)>("clock_nanosleep");
    return in_game() ? 0 : wait(clock, flags, time, rest);
}
SDL_Window* SDL_CreateWindow(const char* title, int x, int y, int w, int h, uint32_t flags) {
    static const auto create = real<SDL_Window* (*)(const char*, int, int, int, int, uint32_t)>("SDL_CreateWindow");
    std::istringstream size(setting("WORD_CHECK_WINDOW", "1920 1080"));
    size >> w >> h;
    return create(title, x, y, w, h, flags);
}
int SDL_UpdateTexture(SDL_Texture* texture, const SDL_Rect* area, const void* pixels, int pitch) {
    static const auto update = real<int (*)(SDL_Texture*, const SDL_Rect*, const void*, int)>("SDL_UpdateTexture");
    return draws_now() ? update(texture, area, pixels, pitch) : 0;
}
int SDL_RenderCopy(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* from, const SDL_Rect* to) {
    using Copy = int (*)(SDL_Renderer*, SDL_Texture*, const SDL_Rect*, const SDL_Rect*);
    static const auto copy = real<Copy>("SDL_RenderCopy");
    return draws_now() ? copy(renderer, texture, from, to) : 0;
}
int SDL_RenderFillRect(SDL_Renderer* renderer, const SDL_Rect* area) {
    static const auto fill = real<int (*)(SDL_Renderer*, const SDL_Rect*)>("SDL_RenderFillRect");
    return draws_now() ? fill(renderer, area) : 0;
}
void SDL_RenderPresent(SDL_Renderer* renderer) {
    static const auto present = real<void (*)(SDL_Renderer*)>("SDL_RenderPresent");
    static const auto read = real<int (*)(SDL_Renderer*, const void*, uint32_t, void*, int)>("SDL_RenderReadPixels");
    static const auto size = real<int (*)(SDL_Renderer*, int*, int*)>("SDL_GetRendererOutputSize");
    int width = 0, height = 0;
    if (draws_now() && size(renderer, &width, &height) == 0 && width > 0 && height > 0) {
        static std::vector<uint32_t> pixels;
        pixels.resize(static_cast<size_t>(width) * height);
        if (read(renderer, nullptr, rgb888, pixels.data(), width * 4) == 0) {
            for (uint32_t& pixel : pixels) pixel &= 0xffffff;
            watcher().window_picture(pixels.data(), width, height);
        }
        present(renderer);
    }
    ++watcher().shown;
}
}
