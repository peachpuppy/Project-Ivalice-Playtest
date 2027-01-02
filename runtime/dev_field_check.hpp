// SPDX-License-Identifier: GPL-3.0-or-later
// IVALICE_DEV_FIELD_ROWS=check: proves that the thread of dev_field_rows.hpp draws what the game's thread would draw.
// Used by dev_geometry.cpp, only for tests: it costs two more drawings for every picture.
//
// The thread copies the pieces but reads the texture memory itself. So every picture of the run, with a page of ours or
// without, is drawn three times from one copy: at once, on the thread, and at the last moment at which the thread could
// still be drawing. If somebody changed the textures in between without waiting, the three are not the same.
//
// IVALICE_DEV_FIELD_ROWS=break shows that the check can fail: it changes the textures while the thread draws. The
// picture on the screen is spoiled too.
#pragma once

#include "dev_field_rows.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace dev_geometry {

class FieldCheck {
public:
    static bool is_on() {
        static const bool is_wanted = is_asked_for("check") || breaks_textures();
        return is_wanted;
    }

    // Right after the picture itself has been started. `has_page`: a page of ours lies over this picture.
    void start(melonDS::GPU& gpu, bool has_page) {
        forget();
        if (!is_on() || !gpu.GPU3D.RenderingEnabled || !waited.take(gpu, gpu.GPU3D.GetRenderWidth())) {
            return;
        }
        threaded.take(gpu, gpu.GPU3D.GetRenderWidth());
        size = static_cast<std::size_t>(gpu.GPU3D.GetRenderWidth()) * dev_render_scale::detail::Rows;
        keep(waited.draw_taken(gpu));
        const std::thread::id game_thread = std::this_thread::get_id();
        thread.start([this, &gpu, game_thread] {
            was_beside_the_game = std::this_thread::get_id() != game_thread;
            threaded_rows = threaded.draw_taken(gpu, dev_render_scale::Renderer::field_workers());
        });
        is_started = true;
        pictures_with_page += has_page;
        if (breaks_textures()) {
            turn_textures(gpu);
        }
    }

    // Before anything of the next picture is touched.
    void finish(melonDS::GPU& gpu) {
        if (!is_started) {
            return;
        }
        thread.wait();
        ++pictures;
        different_on_thread += !is_kept(threaded_rows);
        different_at_the_end += !is_kept(waited.draw_taken(gpu));
        on_the_thread += was_beside_the_game;
        is_started = false;
        if (breaks_textures()) {
            turn_textures(gpu); // back to what they were
        }
    }

    void forget() {
        thread.wait();
        is_started = false;
    }

    void report() const {
        if (is_on()) {
            std::fprintf(stderr,
                         "DEV_FIELD_ROWS pictures=%llu on_the_thread=%llu with_page=%llu different_on_thread=%llu "
                         "different_at_the_end=%llu\n",
                         pictures, on_the_thread, pictures_with_page, different_on_thread, different_at_the_end);
        }
    }

private:
    static bool is_asked_for(const char* what) {
        const char* text = std::getenv("IVALICE_DEV_FIELD_ROWS");
        return text && !std::strcmp(text, what);
    }
    static bool breaks_textures() {
        static const bool is_wanted = is_asked_for("break");
        return is_wanted;
    }
    static void turn_textures(melonDS::GPU& gpu) {
        for (melonDS::u8& texel : gpu.VRAMFlat_Texture) {
            texel ^= 1;
        }
    }

    void keep(const std::uint32_t* rows) { first_rows.assign(rows, rows + size); }
    bool is_kept(const std::uint32_t* rows) const {
        return !std::memcmp(rows, first_rows.data(), size * sizeof(std::uint32_t));
    }

    dev_render_scale::Renderer waited, threaded;
    std::vector<std::uint32_t> first_rows;
    const std::uint32_t* threaded_rows = nullptr;
    std::size_t size = 0;
    bool is_started = false;
    bool was_beside_the_game = false;
    unsigned long long pictures = 0, on_the_thread = 0, pictures_with_page = 0;
    unsigned long long different_on_thread = 0, different_at_the_end = 0;
    DrawingThread thread; // last, so that it has ended before the others go
};

} // namespace dev_geometry
