// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the first rows of the 16:9 picture once more, with the map pieces at the upper edge in step (dev_top_edge.hpp).
// Used by dev_geometry.cpp.
//
// The drawing takes a few milliseconds, too long for the thread that runs the game. So it has a thread of its own. It
// may run while the picture itself is drawn: its pieces and textures do not change before the next vertical blank.
// Whoever changes them earlier has to call wait() first.
#pragma once

#include "dev_render_scale.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <system_error>
#include <thread>

namespace top_edge {

class TopRows {
public:
    TopRows() = default;
    TopRows(const TopRows&) = delete;
    TopRows& operator=(const TopRows&) = delete;

    ~TopRows() {
        {
            std::lock_guard<std::mutex> guard(mutex);
            is_stopping = true;
        }
        changed.notify_all();
        if (thread.joinable()) {
            thread.join();
        }
    }

    // Returns at once. Without a piece out of step there is nothing to draw.
    void start(const melonDS::GPU& gpu, unsigned picture_width) {
        forget();
        const int wrong_rows = dev_render_scale::Renderer::rows_out_of_step(gpu, picture_width);
        if (wrong_rows == 0) {
            return;
        }
        row_count = static_cast<unsigned>(wrong_rows);
        width = picture_width;
        if (!has_thread()) {
            rows = renderer.render_top_rows(gpu, width, row_count);
            return;
        }
        {
            std::lock_guard<std::mutex> guard(mutex);
            job = &gpu;
        }
        changed.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [this] { return job == nullptr; });
    }

    void forget() {
        wait();
        rows = nullptr;
        row_count = 0;
    }

    // nullptr and 0 when every row of the picture is right already, and when the rows have another width than the
    // caller's picture.
    const std::uint32_t* finish(unsigned picture_width, unsigned* count) {
        wait();
        const bool fits = rows != nullptr && width == picture_width;
        *count = fits ? row_count : 0;
        return fits ? rows : nullptr;
    }

private:
    bool has_thread() {
        if (!was_thread_tried) {
            was_thread_tried = true;
            try {
                thread = std::thread(&TopRows::run, this);
            } catch (const std::system_error&) {
                // No thread left: the calling thread draws.
            }
        }
        return thread.joinable();
    }

    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            changed.wait(lock, [this] { return is_stopping || job != nullptr; });
            if (is_stopping) {
                return;
            }
            const melonDS::GPU& gpu = *job;
            lock.unlock();
            const std::uint32_t* drawn = renderer.render_top_rows(gpu, width, row_count);
            lock.lock();
            rows = drawn;
            job = nullptr;
            changed.notify_all();
        }
    }

    dev_render_scale::Renderer renderer;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable changed; // a new job, a finished one, or the end
    const melonDS::GPU* job = nullptr;
    bool is_stopping = false;
    bool was_thread_tried = false;
    const std::uint32_t* rows = nullptr;
    unsigned row_count = 0;
    unsigned width = 0;
};

} // namespace top_edge
