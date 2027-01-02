/* The dragon's snout gets its three missing rows, every other pixel of the portrait and byte of the cartridge stays,
 * and a cartridge with other bytes is left alone. The portrait here is made up; only its pieces lie like the real. */
#include "dev_portrait_repair.h"
#include <stdio.h>

enum { portrait_width = 72, portrait_height = 120, portrait_offset = 1000, cartridge_bytes = 20000 };

static unsigned failures;
static uint8_t cartridge[cartridge_bytes];

static void check(int holds, const char* what) {
    if (!holds) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", what);
    }
}

static int read_cartridge(void* context, uint64_t offset, uint8_t* output, size_t size) {
    (void)context;
    if (offset > cartridge_bytes || size > cartridge_bytes - offset) {
        return 0;
    }
    memcpy(output, cartridge + offset, size);
    return 1;
}

static DevPortraitPlace make_cartridge(void) {
    static const DevPortraitPiece pieces[DEV_PORTRAIT_PIECES] = {
        {16, 96, 0, 32, 16, 32}, {0, 128, 0, 64, 16, 32}, {0, 96, 0, 96, 16, 32},  {0, 0, 16, 64, 32, 32},
        {0, 32, 16, 96, 32, 32}, {0, 64, 48, 64, 24, 32}, {24, 128, 48, 80, 8, 16}, {16, 128, 0, 120, 8, 24},
        {0, 160, 8, 104, 8, 8},  {24, 64, 16, 32, 8, 32},
    };
    for (unsigned i = 0; i < cartridge_bytes; ++i) {
        cartridge[i] = (uint8_t)(1 + i * 7 % 251);
    }
    uint8_t* portrait = cartridge + portrait_offset;
    for (unsigned i = 0; i < DEV_PORTRAIT_PIECES; ++i) {
        dev_portrait_set_piece(portrait, i, pieces[i]);
    }
    for (unsigned y = 160; y < 168; ++y) {
        memset(portrait + DEV_PORTRAIT_SHEET + y * DEV_PORTRAIT_SHEET_WIDTH + 8, 0, 24);
    }
    const DevPortraitPlace place = {portrait_offset,
                                    dev_mods_fnv64(DEV_MODS_FNV_SEED, portrait, DEV_PORTRAIT_BYTES)};
    return place;
}

static unsigned read_number(const uint8_t* rectangle, unsigned number) {
    return rectangle[2 * number] | (unsigned)rectangle[2 * number + 1] << 8;
}

/* Puts the pieces together like the game does. */
static void draw(const uint8_t* portrait, uint8_t* picture) {
    memset(picture, 0, portrait_width * portrait_height);
    for (unsigned piece = 0; piece < DEV_PORTRAIT_PIECES; ++piece) {
        const uint8_t* cut = portrait + DEV_PORTRAIT_HEADER + piece * DEV_PORTRAIT_RECTANGLE;
        const uint8_t* place = cut + DEV_PORTRAIT_PIECES * DEV_PORTRAIT_RECTANGLE;
        const unsigned left = read_number(place, 0);
        const unsigned top = portrait_height - read_number(place, 1);
        for (unsigned y = 0; y < read_number(cut, 3); ++y) {
            for (unsigned x = 0; x < read_number(cut, 2); ++x) {
                const unsigned sheet_y = read_number(cut, 1) + y;
                const unsigned sheet_x = read_number(cut, 0) + x;
                const uint8_t pixel = portrait[DEV_PORTRAIT_SHEET + sheet_y * DEV_PORTRAIT_SHEET_WIDTH + sheet_x];
                if (pixel) {
                    picture[(top + y) * portrait_width + left + x] = pixel;
                }
            }
        }
    }
}

static void test_only_the_snout_changes(DevCardSource repaired) {
    static uint8_t before[portrait_width * portrait_height];
    static uint8_t after[portrait_width * portrait_height];
    static uint8_t portrait[DEV_PORTRAIT_BYTES];
    check(repaired.read(repaired.context, portrait_offset, portrait, sizeof(portrait)), "the portrait can be read");
    draw(cartridge + portrait_offset, before);
    draw(portrait, after);

    const uint8_t* last_row = before + 87 * portrait_width;
    const uint8_t outline = last_row[54];
    /* One sign for each column from 55 to 62: o outline, c the colour of the last row, - nothing. */
    static const char* const tip[3] = {"occcccco", "-occcoo-", "--ooo---"};
    uint8_t* expected = before;
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned column = 0; column < 8; ++column) {
            const unsigned x = 55 + column;
            if (tip[row][column] != '-') {
                expected[(88 + row) * portrait_width + x] = tip[row][column] == 'c' ? last_row[x] : outline;
            }
        }
    }
    check(!memcmp(after, expected, sizeof(after)), "three new rows at the snout, all other pixels as before");
}

/* The game reads in pages of 512 bytes, which begin anywhere in the portrait. */
static void test_reads_in_parts(DevCardSource repaired) {
    static uint8_t whole[cartridge_bytes];
    uint8_t part[512];
    check(repaired.read(repaired.context, 0, whole, sizeof(whole)), "the cartridge can be read");
    check(!memcmp(whole, cartridge, portrait_offset), "bytes before the portrait stay");
    const unsigned end = portrait_offset + DEV_PORTRAIT_BYTES;
    check(!memcmp(whole + end, cartridge + end, cartridge_bytes - end), "bytes behind the portrait stay");

    int same = 1;
    for (unsigned offset = 0; offset + sizeof(part) <= cartridge_bytes; offset += 100) {
        same &= repaired.read(repaired.context, offset, part, sizeof(part)) &&
                !memcmp(part, whole + offset, sizeof(part));
    }
    check(same, "a page has the same bytes as the whole");
    check(!repaired.read(repaired.context, cartridge_bytes - 1, part, 2), "no reading behind the end");
}

static void test_other_bytes_stay(DevCardSource base, DevPortraitPlace place) {
    DevPortraitRepair repair;
    cartridge[portrait_offset + 3000] ^= 1;
    check(dev_portrait_repair_source(&repair, base, place).read == read_cartridge, "another portrait is left alone");
    cartridge[portrait_offset + 3000] ^= 1;

    place.offset = cartridge_bytes - 1;
    check(dev_portrait_repair_source(&repair, base, place).read == read_cartridge, "a short cartridge is left alone");
}

int main(void) {
    const DevPortraitPlace place = make_cartridge();
    const DevCardSource base = {read_cartridge, NULL, cartridge_bytes, cartridge_bytes};
    static DevPortraitRepair repair;
    const DevCardSource repaired = dev_portrait_repair_source(&repair, base, place);
    check(repaired.read == dev_portrait_repair_read, "the expected portrait is repaired");
    check(repaired.size == base.size && repaired.capacity == base.capacity, "the cartridge keeps its size");

    test_only_the_snout_changes(repaired);
    test_reads_in_parts(repaired);
    test_other_bytes_stay(base, place);
    printf("dev_portrait_repair: %u failures\n", failures);
    return failures != 0;
}
