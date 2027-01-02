// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "dev_picture_limits.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace territory_resume {

// States through v0.4.10 could end with a copy of Clan Home after the side strips.
// Consume exactly that old record. Setup supplies the wood even on the first picture after a load.
inline std::size_t skip_old_sheet(const void* data, std::size_t bytes, std::size_t edges) {
    constexpr uint32_t tag = 0x31505254; // TRP1
    constexpr std::size_t pixels = picture_limits::ds_width * picture_limits::ds_height;
    constexpr std::size_t size = (1 + pixels) * sizeof(uint32_t);
    if (!data || bytes < size) {
        return bytes;
    }
    const std::size_t prefix = bytes - size;
    if (prefix && prefix != edges) {
        return bytes;
    }
    uint32_t marker;
    std::memcpy(&marker, static_cast<const unsigned char*>(data) + prefix, sizeof(marker));
    return marker == tag ? prefix : bytes;
}

} // namespace territory_resume
