// SPDX-License-Identifier: GPL-3.0-or-later
// A thread that draws one thing at a time for the thread that runs the game. Used by dev_field_rows.hpp.
//
// The work may run while the picture itself is drawn: the pieces and textures do not change before the next vertical
// blank. Whoever changes them earlier has to call wait() first.
#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>

namespace dev_geometry {

class DrawingThread {
public:
    DrawingThread() = default;
    DrawingThread(const DrawingThread&) = delete;
    DrawingThread& operator=(const DrawingThread&) = delete;

    ~DrawingThread() {
        {
            std::lock_guard<std::mutex> guard(mutex);
            is_stopping = true;
        }
        changed.notify_all();
        if (thread.joinable()) {
            thread.join();
        }
    }

    // Returns at once. Without a thread the caller does the work itself.
    void start(std::function<void()> next) {
        wait();
        if (!has_thread()) {
            next();
            return;
        }
        {
            std::lock_guard<std::mutex> guard(mutex);
            work = std::move(next);
            is_busy = true;
        }
        changed.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [this] { return !is_busy; });
    }

private:
    bool has_thread() {
        if (!was_thread_tried) {
            was_thread_tried = true;
            try {
                thread = std::thread(&DrawingThread::run, this);
            } catch (const std::system_error&) {
                // No thread left on this machine.
            }
        }
        return thread.joinable();
    }

    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            changed.wait(lock, [this] { return is_stopping || is_busy; });
            if (is_stopping) {
                return;
            }
            lock.unlock();
            work();
            lock.lock();
            is_busy = false;
            changed.notify_all();
        }
    }

    std::thread thread;
    std::mutex mutex;
    std::condition_variable changed; // new work, finished work, or the end
    std::function<void()> work;
    bool is_busy = false;
    bool is_stopping = false;
    bool was_thread_tried = false;
};

} // namespace dev_geometry
