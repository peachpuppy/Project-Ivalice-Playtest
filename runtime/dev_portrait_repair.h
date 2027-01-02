#ifndef IVALICE_DEV_PORTRAIT_REPAIR_H
#define IVALICE_DEV_PORTRAIT_REPAIR_H
/* The portrait of the dragon Gilmunto ends flat at the snout: the last three rows of the drawing were never put into
 * the game's data. Two other dragons have the same drawing with these rows, only one column and one row away.
 * ivalice_dev_boot.c wraps the cartridge with this file, so every screen gets the whole portrait. The player's game
 * file is only read, never changed.
 *
 * Nothing of the picture is stored here: the new pixels repeat colours of the last row that is there. */
#include "dev_card.h"
#include "dev_mods.h" /* dev_mods_fnv64 */
#include <string.h>

/* A portrait in menu/face_rom/face.pak: an 8 byte header, the rectangles cut from the sheet, their places in the
 * portrait, the sheet (one byte for each pixel), 256 colours. A rectangle is four 16-bit numbers. */
#define DEV_PORTRAIT_BYTES 6056u
#define DEV_PORTRAIT_PIECES 10u
#define DEV_PORTRAIT_HEADER 8u
#define DEV_PORTRAIT_RECTANGLE 8u
#define DEV_PORTRAIT_SHEET_WIDTH 32u
#define DEV_PORTRAIT_SHEET (DEV_PORTRAIT_HEADER + 2 * DEV_PORTRAIT_PIECES * DEV_PORTRAIT_RECTANGLE)

/* Where the portrait lies on the cartridge, and the FNV-1a 64 of its bytes there. */
typedef struct DevPortraitPlace {
    uint64_t offset;
    uint64_t hash;
} DevPortraitPlace;

static const DevPortraitPlace dev_portrait_gilmunto = {0x040E0198u, 0x8DCC0B19EE8470A1ull};

typedef struct DevPortraitRepair {
    DevCardSource base;
    uint64_t offset;
    uint8_t portrait[DEV_PORTRAIT_BYTES]; /* the repaired one */
} DevPortraitRepair;

/* `up` counts from the lower edge of the portrait to the upper edge of the piece. */
typedef struct DevPortraitPiece {
    uint16_t sheet_x, sheet_y;
    uint16_t x, up;
    uint16_t width, height;
} DevPortraitPiece;

/* A new row of the snout: outline from `begin` up to `end`, with colours between. Both ends are one past the last. */
typedef struct DevPortraitRow {
    unsigned begin, colours_begin, colours_end, end;
} DevPortraitRow;

static inline void dev_portrait_write_rectangle(uint8_t* out, unsigned x, unsigned y, unsigned width, unsigned height) {
    const unsigned numbers[4] = {x, y, width, height};
    for (unsigned i = 0; i < 4; ++i) {
        out[2 * i] = (uint8_t)numbers[i];
        out[2 * i + 1] = (uint8_t)(numbers[i] >> 8);
    }
}

static inline void dev_portrait_set_piece(uint8_t* portrait, unsigned number, DevPortraitPiece piece) {
    uint8_t* cut = portrait + DEV_PORTRAIT_HEADER + number * DEV_PORTRAIT_RECTANGLE;
    uint8_t* place = cut + DEV_PORTRAIT_PIECES * DEV_PORTRAIT_RECTANGLE;
    dev_portrait_write_rectangle(cut, piece.sheet_x, piece.sheet_y, piece.width, piece.height);
    dev_portrait_write_rectangle(place, piece.x, piece.up, piece.width, piece.height);
}

/* The size of the portrait and the number of its pieces stay. Two pieces that touch each other, on the sheet and in
 * the portrait, become one; the piece that is free now shows an empty part of the sheet right below the snout. */
static inline void dev_portrait_complete_snout(uint8_t* portrait) {
    const DevPortraitPiece joined = {0, 96, 0, 96, 16, 64};
    const DevPortraitPiece below_snout = {16, 160, 48, 32, 16, 8};
    dev_portrait_set_piece(portrait, 1, joined);
    dev_portrait_set_piece(portrait, 2, below_snout);

    /* The snout's last row in the game's data. Column 0 of both is column 48 of the portrait. */
    uint8_t* sheet = portrait + DEV_PORTRAIT_SHEET;
    const uint8_t* last_row = sheet + 95 * DEV_PORTRAIT_SHEET_WIDTH;
    uint8_t* new_row = sheet + below_snout.sheet_y * DEV_PORTRAIT_SHEET_WIDTH + below_snout.sheet_x;
    const uint8_t outline = last_row[6];

    /* The shape of the tip is the one of the two other dragons. */
    static const DevPortraitRow rows[3] = {{7, 8, 14, 15}, {8, 9, 12, 14}, {9, 9, 9, 12}};
    for (unsigned row = 0; row < 3; ++row) {
        for (unsigned x = rows[row].begin; x < rows[row].end; ++x) {
            const int is_colour = x >= rows[row].colours_begin && x < rows[row].colours_end;
            new_row[x] = is_colour ? last_row[x] : outline;
        }
        new_row += DEV_PORTRAIT_SHEET_WIDTH;
    }
}

/* DevCardRead: the bytes of the wrapped cartridge, with the repaired portrait in its place. */
static inline int dev_portrait_repair_read(void* context, uint64_t offset, uint8_t* output, size_t size) {
    const DevPortraitRepair* repair = (const DevPortraitRepair*)context;
    if (!repair->base.read(repair->base.context, offset, output, size)) {
        return 0;
    }
    const uint64_t portrait_end = repair->offset + DEV_PORTRAIT_BYTES;
    const uint64_t read_end = offset + size;
    const uint64_t from = offset > repair->offset ? offset : repair->offset;
    const uint64_t to = read_end < portrait_end ? read_end : portrait_end;
    if (from < to) {
        memcpy(output + (from - offset), repair->portrait + (from - repair->offset), (size_t)(to - from));
    }
    return 1;
}

/* Returns `base` itself when other bytes lie at `place`: another game file, or a mod with its own portrait.
 * `repair` must live as long as the returned source. */
static inline DevCardSource dev_portrait_repair_source(DevPortraitRepair* repair, DevCardSource base,
                                                       DevPortraitPlace place) {
    if (!base.read || base.size < DEV_PORTRAIT_BYTES || place.offset > base.size - DEV_PORTRAIT_BYTES ||
        !base.read(base.context, place.offset, repair->portrait, DEV_PORTRAIT_BYTES) ||
        dev_mods_fnv64(DEV_MODS_FNV_SEED, repair->portrait, DEV_PORTRAIT_BYTES) != place.hash) {
        return base;
    }
    dev_portrait_complete_snout(repair->portrait);
    repair->base = base;
    repair->offset = place.offset;
    const DevCardSource repaired = {dev_portrait_repair_read, repair, base.size, base.capacity};
    return repaired;
}
#endif
