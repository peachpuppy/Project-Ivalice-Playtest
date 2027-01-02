// SPDX-License-Identifier: GPL-3.0-or-later
// The sharper 3D picture (dev_render_scale.hpp) for the live window. Used by dev_geometry.cpp.
//
// The window asks for it when a picture is complete. At that time the 3D engine already has the pieces of the next
// picture. So the pieces are copied when the engine starts a picture, and threads draw the copy while the game goes on.
// At the next vertical blank the sharper picture is put aside together with the DS-sized rows that belong to it.
#pragma once

#include "dev_drawing_thread.hpp"
#include "dev_render_scale.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dev_geometry {

class FinePicture {
public:
    dev_render_scale::Renderer renderer;

    // The window wants the finished picture, so it will probably want the next one too.
    void ask(unsigned wanted_scale) { asked_scale = wanted_scale; }

    // At the vertical blank, before the next picture is taken. Nobody asks while pictures are skipped.
    void read_request() {
        scale = asked_scale;
        asked_scale = 0;
    }

    bool is_wanted() const { return scale > 1; }

    // Copies the pieces as they are now. The caller may have left some out, and can put them back afterwards.
    void take(const melonDS::GPU& gpu, unsigned picture_width) {
        drop_unfinished();
        is_taken = is_wanted() && renderer.take_scaled(gpu, picture_width, scale);
        width = picture_width;
    }

    // Right after the picture itself has been started: the texture memory is then the one that belongs to it.
    void start(const melonDS::GPU& gpu) {
        if (!is_taken) {
            return;
        }
        renderer.allow_drawing();
        const unsigned workers = dev_render_scale::Renderer::scaled_workers(scale, width);
        thread.start([this, &gpu, workers] { renderer.draw_taken(gpu, workers); });
        is_started = true;
    }

    void wait() { thread.wait(); }

    // The picture is complete. `row(y)` gives its DS-sized 3D row.
    template<class Row>
    void finish(Row row) {
        is_finished = is_started && row(0);
        if (!is_finished) {
            drop_unfinished();
            return;
        }
        wait();
        renderer.swap_pixels(pixels);
        rows.resize(static_cast<std::size_t>(width) * dev_render_scale::detail::Rows);
        for (int y = 0; y < dev_render_scale::detail::Rows; ++y) {
            std::copy_n(row(y), width, rows.data() + static_cast<std::size_t>(y) * width);
        }
        finished_width = width;
        finished_scale = scale;
        is_taken = is_started = false;
    }

    void drop_unfinished() {
        renderer.stop();
        wait();
        is_taken = is_started = false;
    }

    void forget() {
        drop_unfinished();
        is_finished = false;
        scale = asked_scale = 0;
    }

    bool has_finished(unsigned picture_width, unsigned picture_scale) const {
        return is_finished && finished_width == picture_width && finished_scale == picture_scale;
    }
    const std::uint32_t* finished_pixels() const { return pixels.data(); }
    const std::uint32_t* finished_rows() const { return rows.data(); }

private:
    std::vector<std::uint32_t> pixels, rows;
    unsigned scale = 0, asked_scale = 0, width = 0;
    unsigned finished_scale = 0, finished_width = 0;
    bool is_taken = false;
    bool is_started = false;
    bool is_finished = false;
    DrawingThread thread; // last, so that it has ended before the others go
};

} // namespace dev_geometry
