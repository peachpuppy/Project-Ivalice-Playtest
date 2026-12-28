// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The parts of the software renderer that it keeps to itself: how far its thread has drawn the picture. finished_row()
// waits for one row of it.
#pragma once

#include "GPU3D.h"
#include "GPU3D_Soft.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

// What the renderer waits on; its functions are in dev_geometry.cpp.
namespace melonDS::Platform {
struct Semaphore {
    std::mutex mutex;
    std::condition_variable condition;
    unsigned count = 0;
};
}

namespace dev_geometry {

template <typename Tag, typename Tag::type Member>
struct DevRowsAccess {
    friend typename Tag::type dev_rows_member(Tag) { return Member; }
};
struct DevRowsProgress {
    using type = std::atomic_int melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevRowsProgress);
};
struct DevRowsSemaphore {
    using type = melonDS::Platform::Semaphore* melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevRowsSemaphore);
};
// Explicit instantiation may name private members; the renderer itself is not changed.
template struct DevRowsAccess<DevRowsProgress, &melonDS::SoftRenderer::RenderedScanlines>;
template struct DevRowsAccess<DevRowsSemaphore, &melonDS::SoftRenderer::Sema_ScanlineCount>;
struct DevRowsRenderDone {
    using type = melonDS::Platform::Semaphore* melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevRowsRenderDone);
};
template struct DevRowsAccess<DevRowsRenderDone, &melonDS::SoftRenderer::Sema_RenderDone>;

// For IVALICE_DEV_2D_STATS (dev_video.cpp): fetches that had to wait for
// their row and the time spent waiting, from any thread. Counting changes no pixel.
inline std::atomic<unsigned long long> rows_waits{0}, rows_wait_ns{0};

inline const uint32_t* finished_row(melonDS::SoftRenderer& soft, int y) {
    std::atomic_int& done = soft.*dev_rows_member(DevRowsProgress{});
    if (done.load(std::memory_order_acquire) <= y) {
        const auto begin = std::chrono::steady_clock::now();
        // Every progress store is followed by a post under this mutex, so no wakeup is lost.
        melonDS::Platform::Semaphore* const semaphore = soft.*dev_rows_member(DevRowsSemaphore{});
        {
            std::unique_lock lock(semaphore->mutex);
            semaphore->condition.wait(lock, [&] { return done.load(std::memory_order_acquire) > y; });
        }
        rows_waits.fetch_add(1, std::memory_order_relaxed);
        rows_wait_ns.fetch_add(
            static_cast<unsigned long long>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin).count()),
            std::memory_order_relaxed);
    }
    return soft.GetLine(y); // progress > y: returns the row without waiting or taking a token
}

} // namespace dev_geometry
