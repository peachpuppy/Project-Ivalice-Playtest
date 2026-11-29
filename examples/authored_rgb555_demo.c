#include "bitmap_background.h"
#include "frame_bmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 1; } } while (0)

static uint32_t checksum(const uint8_t *bytes, size_t size)
{
    uint32_t value = UINT32_C(0x811c9dc5);
    for (size_t i = 0; i < size; ++i) value = (value ^ bytes[i]) * UINT32_C(0x01000193);
    return value;
}

static int pixel_is(const uint8_t *pixels, size_t x, size_t y,
                    uint8_t red, uint8_t green, uint8_t blue)
{
    const uint8_t *pixel = pixels + (y * 256u + x) * 4u;
    return pixel[0] == red && pixel[1] == green && pixel[2] == blue && pixel[3] == 255;
}

int main(void)
{
    static const uint16_t bars[8] = {0x7fff,0x03ff,0x7fe0,0x03e0,0x7c1f,0x001f,0x7c00,0x0000};
    /* Literal expectation colors/steps; no second RGB555 decoder. */
    static const uint8_t expected_bars[8][3] = {
        {251,251,251},{251,251,0},{0,251,251},{0,251,0},
        {251,0,251},{251,0,0},{0,0,251},{0,0,0}
    };
    static const uint8_t gray[32] = {
        0,8,16,24,32,40,48,56,65,73,81,89,97,105,113,121,
        130,138,146,154,162,170,178,186,195,203,211,219,227,235,243,251
    };
    uint8_t *source = malloc(131072), *rgba = malloc(196608);
    uint8_t *bmp = malloc(196730), *readback = malloc(196730);
    CHECK(source && rgba && bmp && readback);
    for (size_t y = 0; y < 256; ++y) {
        for (size_t x = 0; x < 256; ++x) {
            uint16_t word;
            if (y < 64) word = (uint16_t)(0x8000u | bars[x / 32u]);
            else if (y < 128) {
                unsigned component = (unsigned)(x / 8u);
                word = (uint16_t)(0x8000u | component | (component << 5) | (component << 10));
            } else if (y < 192) {
                word = ((x / 16u + (y - 128u) / 16u) % 2u == 0u) ? 0xffffu : 0x0000u;
            } else word = 0x801fu; /* This source region must be cropped out. */
            size_t offset = (y * 256u + x) * 2u;
            source[offset] = (uint8_t)word;
            source[offset + 1u] = (uint8_t)(word >> 8);
        }
    }
    uint32_t source_before = checksum(source, 131072);
    BitmapBackgroundInput input = {source, 131072, 512, 0x4210};
    BitmapBackgroundOutput output = {rgba, 196608, 1024};
    CHECK(bitmap_background_render(&input, &output) == BITMAP_BACKGROUND_OK);
    CHECK(checksum(source, 131072) == source_before);
    CHECK(checksum(rgba, 196608) == UINT32_C(0xb1f3fdc5));
    for (size_t bar = 0; bar < 8; ++bar) {
        const uint8_t *color = expected_bars[bar];
        CHECK(pixel_is(rgba, bar * 32u, 0, color[0], color[1], color[2]));
        CHECK(pixel_is(rgba, bar * 32u + 31u, 63, color[0], color[1], color[2]));
    }
    for (size_t step = 0; step < 32; ++step) {
        CHECK(pixel_is(rgba, step * 8u, 64, gray[step], gray[step], gray[step]));
        CHECK(pixel_is(rgba, step * 8u + 7u, 127, gray[step], gray[step], gray[step]));
    }
    for (size_t cell_y = 0; cell_y < 4; ++cell_y) {
        for (size_t cell_x = 0; cell_x < 16; ++cell_x) {
            uint8_t level = ((cell_x + cell_y) % 2u == 0u) ? 251 : 130;
            CHECK(pixel_is(rgba, cell_x * 16u, 128u + cell_y * 16u, level, level, level));
            CHECK(pixel_is(rgba, cell_x * 16u + 15u, 143u + cell_y * 16u, level, level, level));
        }
    }
    FrameRgba8 frame = {rgba, 196608, 256, 192, 1024};
    FrameBmpResult encoded = frame_bmp_encode(&frame, bmp, 196730);
    CHECK(encoded.status == FRAME_BMP_OK && encoded.size == 196730);
    CHECK(checksum(bmp, encoded.size) == UINT32_C(0x3ade9d19));
    CHECK(bmp[0] == 'B' && bmp[1] == 'M' && bmp[10] == 122);
    CHECK(bmp[18] == 0 && bmp[19] == 1 && bmp[22] == 192 && bmp[23] == 0);
    CHECK(bmp[122] == 130 && bmp[123] == 130 && bmp[124] == 130 && bmp[125] == 255);
    size_t top_left = 122u + 191u * 1024u;
    CHECK(bmp[top_left] == 251 && bmp[top_left + 1u] == 251 && bmp[top_left + 2u] == 251);
    /* No arguments or input files. This sole fixed artifact is written and read back. */
    FILE *file = fopen("authored_rgb555_demo.bmp", "wb"); CHECK(file != NULL);
    size_t count = fwrite(bmp, 1, encoded.size, file); int closed = fclose(file);
    CHECK(count == encoded.size && closed == 0);
    file = fopen("authored_rgb555_demo.bmp", "rb"); CHECK(file != NULL);
    count = fread(readback, 1, encoded.size, file);
    int extra = fgetc(file), read_error = ferror(file); closed = fclose(file);
    CHECK(count == encoded.size && extra == EOF && !read_error && closed == 0);
    CHECK(memcmp(bmp, readback, encoded.size) == 0);
    printf("PASS: %u focused authored demo checks\n", checks);
    printf("RGBA196608/FNVb1f3fdc5 BMP196730/FNV3ade9d19\n");
    free(source); free(rgba); free(bmp); free(readback);
    return 0;
}
