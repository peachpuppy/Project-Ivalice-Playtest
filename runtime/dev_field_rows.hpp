// SPDX-License-Identifier: GPL-3.0-or-later
// The live 3D picture without the game's windows, for a page of ours that lies over the field (dev_battle_unit_view.hpp).
// Used by dev_geometry.cpp.
//
// The game's own picture has to keep its windows, so this is a second drawing for every picture while the page is open.
// Waiting for it would take several milliseconds. Therefore the pieces are copied, and a thread of its own draws the
// copy while the game goes on, with helpers on a computer that has enough processors. The rows are read last, when the
// picture is put together.
#pragma once

#include "dev_drawing_thread.hpp"
#include "dev_render_scale.hpp"

#include <cstddef>
#include <cstdint>

namespace dev_geometry {

class FieldRows {
public:
    // Copies the pieces as they are now: the caller has left the windows out, and puts them back afterwards.
    // False if the picture can only be drawn by the game's own renderer.
    bool take(const melonDS::GPU& gpu, unsigned picture_width) {
        forget();
        is_taken = renderer.take(gpu, picture_width);
        width = is_taken ? picture_width : 0;
        return is_taken;
    }

    // Call it right after the picture itself has been started: the texture memory is then the one that belongs to it.
    void start(const melonDS::GPU& gpu) {
        if (is_taken) {
            renderer.allow_drawing();
            thread.start([this, &gpu] {
                rows = renderer.draw_taken(gpu, dev_render_scale::Renderer::field_workers());
            });
        }
    }

    void wait() { thread.wait(); }

    // Also when the picture is not finished: nobody will read it.
    void forget() {
        renderer.stop();
        wait();
        is_taken = false;
        rows = nullptr;
        width = 0;
    }

    bool has_picture(unsigned picture_width) const { return is_taken && width == picture_width; }

    // One row of the finished picture; waits until it is finished.
    const std::uint32_t* row(int y) {
        wait();
        return rows ? rows + static_cast<std::size_t>(y) * width : nullptr;
    }

private:
    dev_render_scale::Renderer renderer;
    const std::uint32_t* rows = nullptr;
    bool is_taken = false;
    unsigned width = 0;
    DrawingThread thread; // last, so that it has ended before the others go
};

} // namespace dev_geometry
