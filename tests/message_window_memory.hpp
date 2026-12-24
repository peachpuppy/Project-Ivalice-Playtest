#pragma once
// The game's memory with message windows in it, authored for tests that read them through dev_message_windows.hpp.
#include "dev_message_windows.hpp"

#include <cstdint>
#include <vector>

namespace windows = viewer_message_windows;
using windows::MessageWindow;

// The game's memory with a list of open windows.
class GameMemory {
public:
    GameMemory() : bytes(viewer_shop::ram_size) {
        write(windows::window_manager_pointer, manager);
    }

    void open(const std::vector<MessageWindow>& list) {
        write(manager, list.empty() ? 0 : address(0));
        for (size_t i = 0; i < list.size(); ++i) {
            const MessageWindow& window = list[i];
            const uint32_t at = address(i);
            write(at, i ? address(i - 1) : 0);
            write(at + windows::next_window_offset, i + 1 < list.size() ? address(i + 1) : 0);
            write(at + windows::box_offset, pair(window.box.x, window.box.y));
            write(at + windows::box_offset + 4, pair(window.box.w, window.box.h));
            write(at + windows::size_offset, static_cast<uint32_t>(window.size));
            const uint32_t darkening = window.darkens_page ? windows::mode_darkens_page : 0;
            const uint32_t describing = window.is_description ? windows::mode_describes : 0;
            write(at + windows::mode_offset, windows::window_in_use | darkening | describing);
            write(at + windows::phase_offset, window.phase);
            write(at + windows::self_offset, at);
            write(at + windows::answers_offset, window.has_answers ? 0x40003 : windows::no_answers);
        }
    }

    void write(uint32_t at, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) {
            bytes.at(at - viewer_shop::ram_base + i) = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    static uint32_t address(size_t index) { return 0x02002000 + static_cast<uint32_t>(index) * 0x1000; }
    viewer_shop::Ram view() const { return {bytes.data()}; }

private:
    static constexpr uint32_t manager = 0x02001000;
    std::vector<uint8_t> bytes;

    static uint32_t pair(int low, int high) {
        return static_cast<uint16_t>(low) | static_cast<uint32_t>(static_cast<uint16_t>(high)) << 16;
    }
};
