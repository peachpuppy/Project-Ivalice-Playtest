// The game's reads and writes of the video registers and the video memory, and what the borrowed 2D renderer asks for.
// Part of dev_video.cpp.

// Whether an address lies in a stretch of registers. `end` is the first address behind it.
static bool is_within(uint32_t address, uint32_t first, uint32_t end) {
    return address >= first && address < end;
}

static bool is_video_memory(uint32_t address) {
    return is_within(address, video_memory, video_memory_end);
}

static bool is_bank_register(uint32_t address) {
    return is_within(address, bank_control, bank_control_end);
}

static bool is_power_register(uint32_t address) {
    return is_within(address, power_control, power_control_end);
}

static bool is_engine_register(uint32_t address) {
    return is_within(address, main_engine, main_engine + engine_size) ||
           is_within(address, sub_engine, sub_engine + engine_size);
}

// Some registers exist only once and lie in the main engine: the line counter, the 3D settings, the capture. At their
// place in the sub engine nothing happens, and reading gives zero.
static bool is_unused_by_sub_engine(uint32_t address) {
    return is_within(address, sub_engine + raster_status, sub_engine + layer_control) ||
           is_within(address, sub_engine + after_blend, sub_engine + video_registers::master_bright);
}

int dev_video_address(unsigned cpu, uint32_t address) {
    if (dev_geometry_address(cpu, address)) {
        return 1;
    }
    if (cpu >= 2) {
        return 0;
    }
    if (is_video_memory(address)) {
        return 1;
    }
    // The ARM7 may only read which banks it has.
    if (cpu == 1) {
        return address == arm7_bank_status;
    }
    return is_engine_register(address) || is_bank_register(address) || is_power_register(address);
}

static void check_access(unsigned cpu, uint32_t address, unsigned bytes) {
    if (!dev_video_address(cpu, address) || (bytes != 1 && bytes != 2 && bytes != 4) || (address & (bytes - 1u))) {
        dev_fail("invalid video access");
    }
}

// Which bank a register byte belongs to, or -1. The two last ones lie behind WRAMCNT.
static int bank_index(uint32_t address) {
    const unsigned offset = address - bank_control;
    if (offset < 7) {
        return static_cast<int>(offset);
    }
    return offset == 8 ? 7 : offset == 9 ? 8 : -1;
}

static uint32_t bits_of(unsigned bytes) {
    return bytes == 4 ? UINT32_MAX : (1u << (8 * bytes)) - 1u;
}

// The part of a register that is read with 1, 2 or 4 bytes.
static uint32_t read_part(uint32_t whole, uint32_t address, unsigned bytes) {
    return (whole >> ((address & 3u) * 8u)) & bits_of(bytes);
}

// The register after 1, 2 or 4 bytes of it were written.
static uint32_t write_part(uint32_t whole, uint32_t address, uint32_t value, unsigned bytes) {
    const unsigned shift = (address & 3u) * 8u;
    const uint32_t mask = bits_of(bytes) << shift;
    return (whole & ~mask) | ((value << shift) & mask);
}

static void write_banks(uint32_t address, uint32_t value, unsigned bytes) {
    if (uint64_t(address) + bytes > bank_control_end) {
        dev_fail("invalid VRAM register access");
    }
    for (unsigned i = 0; i < bytes; ++i) {
        if (address + i == shared_ram_control) {
            dev_fail("WRAMCNT requires runtime ownership");
        }
        const int bank = bank_index(address + i);
        if (bank >= 0) {
            nds_vram_map(static_cast<unsigned>(bank), static_cast<uint8_t>(value >> (8 * i)));
        }
    }
}

static uint32_t read_banks(uint32_t address, unsigned bytes) {
    uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i) {
        if (address + i == shared_ram_control) {
            dev_fail("WRAMCNT requires runtime ownership");
        }
        const int bank = bank_index(address + i);
        if (bank >= 0) {
            value |= uint32_t{nds_vramcnt(static_cast<unsigned>(bank))} << (8 * i);
        }
    }
    return value;
}

// The game can write a fade but not read it, so we remember what it wrote.
static void remember_fade(uint8_t& fade, uint32_t fade_address, uint32_t address, uint32_t value, unsigned bytes) {
    if (address <= fade_address && address + bytes > fade_address) {
        fade = static_cast<uint8_t>((value >> (8u * (fade_address - address))) & fade_bits);
    }
}

// Stops the program when the game asks for a picture that this program cannot draw.
static void check_display_support(uint32_t address) {
    const uint32_t offset = address & offset_bits;
    const bool is_main = !(address & sub_engine_bit);
    const uint32_t display = nds_gpu2d_read(address & ~offset_bits, 4);
    if (!dev_geometry_enabled() && (display & shows_3d_mask) == shows_3d && is_main) {
        dev_fail("3D layer unsupported");
    }
    if (is_main && ((display >> display_mode_shift) & 3u) == display_from_memory) {
        dev_fail("main-memory display unsupported");
    }
    if (!dev_geometry_enabled() && is_within(offset, capture_control, capture_control_end) &&
        (nds_gpu2d_read(main_engine + capture_control, 4) & captures_3d) == captures_3d) {
        dev_fail("3D capture unsupported");
    }
}

static void write_engine_register(uint32_t address, uint32_t value, unsigned bytes) {
    const uint32_t offset = address & offset_bits;
    if (is_within(offset, raster_status, layer_control)) {
        dev_fail("raster register requires runtime ownership");
    }
    if (is_within(offset, control_3d, control_3d_end)) {
        // Settings of the 3D picture, kept although nothing is drawn. Bits 12 and 13 would confirm errors that cannot
        // happen here; bit 15 and the upper half do not exist.
        constexpr uint32_t control_3d_bits = 0x4fff;
        display3d = static_cast<uint16_t>(write_part(display3d, offset, value, bytes) & control_3d_bits);
        return;
    }
    if (is_within(offset, display_fifo, display_fifo_end)) {
        dev_fail("main-memory display FIFO unsupported");
    }
    if (track_effect && (power & main_engine_power) &&
        is_within(address, main_engine + affine_layer_3, main_engine + affine_layer_3_end)) {
        spell_light.write(address, value, bytes);
    }
    remember_fade(main_fade, main_engine + blend_fade, address, value, bytes);
    remember_fade(sub_fade, sub_engine + blend_fade, address, value, bytes);
    nds_gpu2d_write(address, value, bytes);
    check_display_support(address);
}

void dev_video_write(unsigned cpu, uint32_t address, uint32_t value, unsigned bytes) {
    check_access(cpu, address, bytes);
    if (dev_geometry_address(cpu, address)) {
        dev_geometry_write(address, value, bytes);
        return;
    }
    if (is_video_memory(address)) {
        if (uint64_t(address) + bytes > video_memory_end) {
            dev_fail("invalid video access");
        }
        nds_video_write(cpu ? 7 : 9, address, value, bytes);
        return;
    }
    if (cpu) {
        dev_fail("ARM7 video register write unavailable");
    }
    if (is_unused_by_sub_engine(address)) {
        return;
    }
    if (is_power_register(address)) {
        power = static_cast<uint16_t>(write_part(power, address, value, bytes) & power_bits);
        dev_geometry_power(power);
        return;
    }
    if (is_bank_register(address)) {
        write_banks(address, value, bytes);
        return;
    }
    write_engine_register(address, value, bytes);
}

uint32_t dev_video_read(unsigned cpu, uint32_t address, unsigned bytes) {
    // Only for tests of the video clock alone. In the game dev_raster.c answers this register.
    if (address == main_engine + line_counter && bytes == 2) {
        return static_cast<uint32_t>((system_ticks / ticks_per_line) % lines_per_picture);
    }
    check_access(cpu, address, bytes);
    if (dev_geometry_address(cpu, address)) {
        return dev_geometry_read(address, bytes);
    }
    if (is_video_memory(address)) {
        return nds_video_read(cpu ? 7 : 9, address, bytes);
    }
    if (cpu == 1 && address == arm7_bank_status) {
        return nds_vramstat();
    }
    if (is_unused_by_sub_engine(address)) {
        return 0;
    }
    if (is_power_register(address)) {
        return read_part(power, address, bytes);
    }
    if (is_bank_register(address)) {
        return read_banks(address, bytes);
    }
    const uint32_t offset = address & offset_bits;
    if (is_within(offset, raster_status, layer_control)) {
        dev_fail("raster register requires runtime ownership");
    }
    if (is_within(offset, control_3d, control_3d_end)) {
        return read_part(display3d, address, bytes);
    }
    if (is_within(offset, display_fifo, display_fifo_end)) {
        dev_fail("main-memory display FIFO unsupported");
    }
    return nds_gpu2d_read(address, bytes);
}

uint16_t nds_powercontrol9() {
    return power;
}

const uint32_t* nds_gpu3d_capture_line(int y) {
    if (dev_geometry_enabled()) {
        return dev_geometry_line(y);
    }
    dev_fail("3D capture unsupported");
}

const uint32_t* nds_gpu3d_wide_line(int y) {
    if (dev_geometry_enabled() && dev_geometry_width() > ds_columns) {
        return dev_geometry_wide_line(y);
    }
    dev_fail("wide 3D unsupported");
}

// Only read for a sky repair that other games need.
const uint32_t* nds_gpu3d_wide_attr_line(int) {
    return nullptr;
}

uint16_t nds_gpu3d_output_width() {
    return static_cast<uint16_t>(dev_geometry_enabled() ? dev_geometry_width() : ds_columns);
}

// Rows that are fetched later, when the 3D engine has drawn them (IVALICE_DEV_3D_ROWS, dev_geometry.h).
uint32_t nds_gpu3d_line_defer(int y) {
    return dev_geometry_enabled() ? dev_geometry_line_defer(y) : 0u;
}

void nds_gpu3d_line_fetch(int y, uint32_t token, uint32_t* out) {
    dev_geometry_line_fetch(y, token, out);
}

bool nds_gpu3d_display_readback_latency() {
    return false;
}

bool nds_gpu3d_projection_has_perspective() {
    return dev_geometry_perspective() != 0;
}

static uint16_t render_xpos;

void nds_gpu3d_set_render_xpos(uint16_t x) {
    render_xpos = x;
    if (dev_geometry_enabled()) {
        dev_geometry_xpos(x);
    }
}

uint16_t nds_gpu3d_render_xpos() {
    return dev_geometry_enabled() ? dev_geometry_get_xpos() : render_xpos;
}

uint32_t nds_gpu3d_render_polygon_count() {
    return dev_geometry_polygons();
}

// The 2D renderer asks for a special case of another game.
bool nds_title_patches_mph_adaptive_centered_native() {
    return false;
}

// The 2D renderer's threads report to a profiler that this program does not have.
void nds_hostprof_register_current_thread(NdsHostProfRole) {}

void nds_hostprof_unregister_current_thread() {}

namespace nds_emu_detail {
NdsEmuProfile g_profile{};
bool g_sampling = false;
bool g_enabled = false;
uint8_t g_cur = NDS_EMU_NONE;
uint64_t g_last = 0;
uint64_t g_bus_gate = 0;
uint64_t g_bus_modulus = 0;
uint64_t g_modulus = 0;
uint64_t g_round_counter = 0;
} // namespace nds_emu_detail

namespace nds_dispatch_timing_detail {
uint64_t g_overhead_ticks = 0;

uint64_t tick_now_slow() {
    dev_fail("profiling unsupported");
}
} // namespace nds_dispatch_timing_detail
