// The big world map's page is read from the game's memory: the map, the ribbon, the regions and which of them are shown.
// Authored memory only, no game data.
#include "dev_world_map_page.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr uint32_t page = 0x021d5060;
constexpr uint32_t entry_list = 0x021d8620;
constexpr uint32_t map_picture = 0x0212f9b0;
constexpr uint32_t land_picture = 0x0212fa34;

struct GameMemory {
    std::vector<uint8_t> ram = std::vector<uint8_t>(0x400000);
    uint32_t entries = 0;

    void word(uint32_t address, uint32_t value) {
        for (uint32_t i = 0; i < 4; ++i) {
            ram[address - 0x02000000 + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    void rect(uint32_t address, int x, int y, int width, int height) {
        word(address, (static_cast<uint32_t>(x) & 0xffff) | static_cast<uint32_t>(y) << 16);
        word(address + 4, static_cast<uint32_t>(width) | static_cast<uint32_t>(height) << 16);
    }

    void part(uint32_t picture, uint32_t cell, bool is_shown, int x, int y, int width, int height) {
        const uint32_t entry = 0x021d8700 + 0x40 * entries;
        word(entry_list + 4 * entries++, entry);
        word(entry + 4, page + 0x24);
        word(entry + 8, (is_shown ? 0x50u : 0x10u) << 16 | 0x1f1f);
        rect(entry + 0x0c, x, y, width, height);
        word(entry + 0x14, picture);
        word(entry + 0x18, (0x1c00u | cell) << 16);
        word(page + 0x2c, entries);
    }

    GameMemory() {
        word(0x02130fc8, 0x021d4ee0); // another page
        word(0x021d4ee0 + 0x20, 256 | 192 << 16);
        word(0x02130fcc, page);
        word(page + 0x20, 408 | 300 << 16);
        word(page + 0x28, entry_list);
        word(map_picture + 8, 0x021d8040);
        rect(0x021d8040, 0, 0, 408, 256);
        rect(0x021d8048, 408, 0, 104, 44);
        word(land_picture + 8, 0x021d8080);
        rect(0x021d8080, 334, 107, 57, 37);
        rect(0x021d8088, 456, 57, 48, 38);
    }
};

void reads_every_part() {
    GameMemory game;
    game.part(0, 0, true, 0, 0, 32, 32);                    // no picture
    game.part(map_picture, 1, true, 0, 255, 104, 44);       // the ribbon's first block
    game.part(map_picture, 0, true, 0, -1, 408, 256);       // the map
    game.part(land_picture, 0, true, 212, 192, 57, 37);     // land
    game.part(land_picture, 1, false, 329, 148, 48, 38);    // land that the story has not shown yet
    const dev_world_map::Page read = dev_world_map::find_page(game.ram.data());
    CHECK(read.count == 4 && read.map == 1);
    CHECK(read.parts[0].place.y == 255 && read.parts[0].cell.x == 408 && read.parts[0].picture == map_picture);
    CHECK(read.parts[1].place.y == -1);
    CHECK(read.parts[2].is_shown && read.parts[2].place.x == 212 && read.parts[2].cell.y == 107);
    CHECK(!read.parts[3].is_shown && read.parts[3].picture == land_picture);
}

void other_pages_have_no_map() {
    CHECK(dev_world_map::find_page(nullptr).count == 0);
    CHECK(dev_world_map::find_page(std::vector<uint8_t>(0x400000).data()).count == 0);
    GameMemory without_map;
    without_map.part(land_picture, 0, true, 212, 192, 57, 37);
    CHECK(dev_world_map::find_page(without_map.ram.data()).count == 0);
}

void broken_entries_are_left_out() {
    GameMemory game;
    game.part(map_picture, 0, true, 0, -1, 408, 256);
    game.part(land_picture, 0, true, 212, 192, 58, 37); // not the size of its picture
    game.part(0x023ffffc, 0, true, 212, 192, 57, 37);   // its picture would lie outside the memory
    game.part(land_picture, 0, true, 212, 192, 57, 37);
    game.word(0x021d8700 + 0x40 * 3 + 4, page);         // belongs to another page
    CHECK(dev_world_map::find_page(game.ram.data()).count == 1);
    game.word(page + 0x2c, 1000); // more than a page can hold
    CHECK(dev_world_map::find_page(game.ram.data()).count == 0);
}

// A page that is half made must not place anything outside of the map, and never take a texel that is not there.
void nothing_outside_of_the_map() {
    GameMemory game;
    game.part(map_picture, 0, true, 0, -1, 408, 256);
    game.part(land_picture, 0, true, 352, 192, 57, 37);    // one column too far
    game.part(land_picture, 0, true, 32000, 192, 57, 37);
    game.part(land_picture, 0, true, 212, -30000, 57, 37);
    game.part(land_picture, 2, true, 212, 192, 57, 37);    // beyond the texture
    game.part(land_picture, 3, true, 212, 192, -57, -37);  // no size
    game.rect(0x021d8090, 456, 107, 57, 37);
    game.rect(0x021d8098, 334, 107, -57, -37);
    CHECK(dev_world_map::find_page(game.ram.data()).count == 1);
}

// Whatever stands in the memory: each piece has a size, lies on the map and has its picture.
void any_memory_is_safe() {
    GameMemory game;
    game.part(map_picture, 0, true, 0, -1, 408, 256);
    for (int i = 0; i < 20; ++i) {
        game.part(land_picture, static_cast<uint32_t>(i % 2), true, 212, 192, 57, 37);
    }
    std::mt19937 random(48);
    constexpr uint32_t first = 0x021d4000;
    constexpr uint32_t bytes = 0x5000;
    for (int round = 0; round < 500; ++round) {
        std::vector<uint8_t> damaged = game.ram;
        for (int i = 0; i < 40; ++i) {
            damaged[first - 0x02000000 + random() % bytes] = static_cast<uint8_t>(random());
        }
        const dev_world_map::Page read = dev_world_map::find_page(damaged.data());
        CHECK(read.count >= 0 && read.count <= dev_world_map::part_capacity && read.map < read.count);
        for (int i = 0; i < read.count; ++i) {
            const dev_world_map::Part& part = read.parts[static_cast<size_t>(i)];
            CHECK(dev_world_map::lies_in(part.place, dev_world_map::whole_page));
            CHECK(dev_world_map::lies_in(part.cell, dev_world_map::texture));
        }
    }
}

} // namespace

int main() {
    reads_every_part();
    other_pages_have_no_map();
    broken_entries_are_left_out();
    nothing_outside_of_the_map();
    any_memory_is_safe();
    std::puts("dev_world_map_page_test ok");
}
