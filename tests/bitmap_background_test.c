#include "bitmap_background.h"
#include "frame_bmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); return 0; } } while (0)

static uint32_t hash_bytes(uint32_t hash, const uint8_t *bytes, size_t size)
{
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * UINT32_C(0x01000193);
    return hash;
}

static void put_word(uint8_t *pixels, size_t stride, size_t x, size_t y, uint16_t word)
{
    pixels[y * stride + x * 2u] = (uint8_t)word;
    pixels[y * stride + x * 2u + 1u] = (uint8_t)(word >> 8);
}

static void make_fixture(uint8_t *pixels, size_t stride)
{
    for (size_t y = 0; y < 256; ++y) memset(pixels + y * stride, 0, 512);
    put_word(pixels, stride, 0, 0, 0x801f);
    put_word(pixels, stride, 255, 0, 0x83e0);
    put_word(pixels, stride, 0, 191, 0xfc00);
    put_word(pixels, stride, 255, 191, 0xffff);
    put_word(pixels, stride, 127, 95, 0xc101);
    put_word(pixels, stride, 1, 0, 0x7fff);
    put_word(pixels, stride, 0, 192, 0x801f);
    put_word(pixels, stride, 255, 255, 0x801f);
}

/* Literal sparse image, deliberately independent of the renderer's word decode. */
static void expected_pixel(size_t x, size_t y, uint8_t expected[4])
{
    static const struct { size_t x, y; uint8_t rgba[4]; } points[] = {
        {0,0,{251,0,0,255}}, {255,0,{0,251,0,255}},
        {0,191,{0,0,251,255}}, {255,191,{251,251,251,255}},
        {127,95,{8,65,130,255}}
    };
    expected[0] = expected[1] = expected[2] = 130; expected[3] = 255;
    for (size_t i = 0; i < sizeof(points) / sizeof(points[0]); ++i)
        if (points[i].x == x && points[i].y == y) memcpy(expected, points[i].rgba, 4);
}

static int failed_without_mutation(const BitmapBackgroundInput *input,
    const BitmapBackgroundOutput *output, BitmapBackgroundStatus status,
    const uint8_t *watched, size_t size)
{
    uint8_t *saved = malloc(size);
    CHECK(saved != NULL);
    memcpy(saved, watched, size);
    CHECK(bitmap_background_render(input, output) == status);
    CHECK(memcmp(watched, saved, size) == 0);
    free(saved);
    return 1;
}

static int invalid_inputs(void)
{
    uint8_t *source = malloc(131072), *pixels = malloc(196608), *saved_source = malloc(131072);
    CHECK(source && pixels && saved_source);
    memset(source, 0x3c, 131072); memset(pixels, 0x5a, 196608);
    memcpy(saved_source, source, 131072);
    BitmapBackgroundInput valid_input = {source, 131072, 512, 0x4210}, input;
    BitmapBackgroundOutput valid_output = {pixels, 196608, 1024}, output;
    CHECK(failed_without_mutation(NULL, &valid_output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    CHECK(failed_without_mutation(&valid_input, NULL, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    input = valid_input; input.pixels = NULL;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    output = valid_output; output.pixels = NULL;
    CHECK(failed_without_mutation(&valid_input, &output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    input = valid_input; input.stride = 511;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    output = valid_output; output.stride = 1023;
    CHECK(failed_without_mutation(&valid_input, &output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    input = valid_input; input.length = 131071;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_SHORT_BUFFER, pixels, 196608));
    output = valid_output; output.length = 196607;
    CHECK(failed_without_mutation(&valid_input, &output, BITMAP_BACKGROUND_SHORT_BUFFER, pixels, 196608));
    input = valid_input; input.stride = SIZE_MAX;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_OVERFLOW, pixels, 196608));
    output = valid_output; output.stride = SIZE_MAX;
    CHECK(failed_without_mutation(&valid_input, &output, BITMAP_BACKGROUND_OVERFLOW, pixels, 196608));
    input = valid_input; input.length = SIZE_MAX;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_OVERFLOW, pixels, 196608));
    output = valid_output; output.length = SIZE_MAX;
    CHECK(failed_without_mutation(&valid_input, &output, BITMAP_BACKGROUND_OVERFLOW, pixels, 196608));
    input = valid_input; input.backdrop = 0x8000;
    CHECK(failed_without_mutation(&input, &valid_output, BITMAP_BACKGROUND_INVALID, pixels, 196608));
    CHECK(memcmp(source, saved_source, 131072) == 0);
    free(source); free(pixels); free(saved_source);
    return 1;
}

static int host_overlaps(void)
{
    enum { SIZE = 400000 };
    uint8_t *arena = malloc(SIZE);
    CHECK(arena != NULL);
    memset(arena, 0, SIZE);
    BitmapBackgroundInput *input = (BitmapBackgroundInput *)(void *)arena;
    BitmapBackgroundOutput *output = (BitmapBackgroundOutput *)(void *)(arena + 64);
    *input = (BitmapBackgroundInput){arena + 256, 131072, 512, 0x4210};
    *output = (BitmapBackgroundOutput){arena + 160000, 196608, 1024};
    CHECK(failed_without_mutation(input, (const BitmapBackgroundOutput *)(const void *)input,
          BITMAP_BACKGROUND_OVERLAP, arena, SIZE));
    input->pixels = arena;
    CHECK(failed_without_mutation(input, output, BITMAP_BACKGROUND_OVERLAP, arena, SIZE));
    input->pixels = arena + 256; output->pixels = arena;
    CHECK(failed_without_mutation(input, output, BITMAP_BACKGROUND_OVERLAP, arena, SIZE));
    output->pixels = arena + 160000; input->pixels = arena + 64;
    CHECK(failed_without_mutation(input, output, BITMAP_BACKGROUND_OVERLAP, arena, SIZE));
    input->pixels = arena + 256; output->pixels = arena + 64;
    CHECK(failed_without_mutation(input, output, BITMAP_BACKGROUND_OVERLAP, arena, SIZE));
    output->pixels = arena + 256;
    CHECK(failed_without_mutation(input, output, BITMAP_BACKGROUND_OVERLAP, arena, SIZE));

    /* Exactly adjacent data spans are valid, with descriptors outside them. */
    BitmapBackgroundInput adjacent_input = {arena, 131072, 512, 0x4210};
    BitmapBackgroundOutput adjacent_output = {arena + 131072, 196608, 1024};
    memset(arena, 0, 131072);
    CHECK(bitmap_background_render(&adjacent_input, &adjacent_output) == BITMAP_BACKGROUND_OK);
    const uint8_t gray[4] = {130,130,130,255};
    CHECK(memcmp(adjacent_output.pixels, gray, 4) == 0);
    CHECK(memcmp(adjacent_output.pixels + 196604, gray, 4) == 0);
    for (size_t i = 0; i < 131072; ++i) CHECK(arena[i] == 0);
    free(arena);
    return 1;
}

static int fixture_and_file(const char *path)
{
    enum { SOURCE_STRIDE = 516, OUTPUT_STRIDE = 1032, SOURCE_SIZE = 256 * SOURCE_STRIDE,
           OUTPUT_SIZE = 192 * OUTPUT_STRIDE, GUARD = 16 };
    uint8_t *source = malloc(SOURCE_SIZE + 2 * GUARD), *saved_source = malloc(SOURCE_SIZE + 2 * GUARD);
    uint8_t *pixels = malloc(OUTPUT_SIZE + 2 * GUARD), *packed_source = malloc(131072);
    uint8_t *packed_pixels = malloc(196608), *bmp = malloc(196730), *readback = malloc(196730);
    CHECK(source && saved_source && pixels && packed_source && packed_pixels && bmp && readback);
    memset(source, 0xa5, SOURCE_SIZE + 2 * GUARD);
    memset(pixels, 0xc7, OUTPUT_SIZE + 2 * GUARD);
    make_fixture(source + GUARD, SOURCE_STRIDE);
    memcpy(saved_source, source, SOURCE_SIZE + 2 * GUARD);
    BitmapBackgroundInput input = {source + GUARD, SOURCE_SIZE, SOURCE_STRIDE, 0x4210};
    BitmapBackgroundOutput output = {pixels + GUARD, OUTPUT_SIZE, OUTPUT_STRIDE};
    BitmapBackgroundInput saved_input = input;
    BitmapBackgroundOutput saved_output = output;
    CHECK(bitmap_background_render(&input, &output) == BITMAP_BACKGROUND_OK);
    CHECK(input.pixels == saved_input.pixels && input.length == saved_input.length &&
          input.stride == saved_input.stride && input.backdrop == saved_input.backdrop);
    CHECK(output.pixels == saved_output.pixels && output.length == saved_output.length &&
          output.stride == saved_output.stride);
    CHECK(memcmp(source, saved_source, SOURCE_SIZE + 2 * GUARD) == 0);
    uint32_t rgba_hash = UINT32_C(0x811c9dc5);
    for (size_t y = 0; y < 192; ++y) {
        for (size_t x = 0; x < 256; ++x) {
            uint8_t expected[4]; expected_pixel(x, y, expected);
            CHECK(memcmp(output.pixels + y * OUTPUT_STRIDE + x * 4, expected, 4) == 0);
        }
        rgba_hash = hash_bytes(rgba_hash, output.pixels + y * OUTPUT_STRIDE, 1024);
        for (size_t i = 1024; i < OUTPUT_STRIDE; ++i) CHECK(output.pixels[y * OUTPUT_STRIDE + i] == 0xc7);
    }
    CHECK(rgba_hash == EXPECTED_RGBA_FNV);
    for (size_t i = 0; i < GUARD; ++i)
        CHECK(pixels[i] == 0xc7 && pixels[GUARD + OUTPUT_SIZE + i] == 0xc7);

    make_fixture(packed_source, 512);
    BitmapBackgroundInput exact_input = {packed_source, 131072, 512, 0x4210};
    BitmapBackgroundOutput exact_output = {packed_pixels, 196608, 1024};
    CHECK(bitmap_background_render(&exact_input, &exact_output) == BITMAP_BACKGROUND_OK);
    for (size_t y = 0; y < 192; ++y)
        CHECK(memcmp(packed_pixels + y * 1024, output.pixels + y * OUTPUT_STRIDE, 1024) == 0);
    /* Last-row padding is optional; missing actual pixel bytes are not. */
    input.length = 255u * SOURCE_STRIDE + 512u;
    output.length = 191u * OUTPUT_STRIDE + 1024u;
    CHECK(bitmap_background_render(&input, &output) == BITMAP_BACKGROUND_OK);
    --input.length;
    CHECK(failed_without_mutation(&input, &output, BITMAP_BACKGROUND_SHORT_BUFFER, pixels, OUTPUT_SIZE + 2 * GUARD));
    ++input.length; --output.length;
    CHECK(failed_without_mutation(&input, &output, BITMAP_BACKGROUND_SHORT_BUFFER, pixels, OUTPUT_SIZE + 2 * GUARD));
    CHECK(memcmp(source, saved_source, SOURCE_SIZE + 2 * GUARD) == 0);

    FrameRgba8 view = {packed_pixels, 196608, 256, 192, 1024};
    FrameBmpResult encoded = frame_bmp_encode(&view, bmp, 196730);
    CHECK(encoded.status == FRAME_BMP_OK && encoded.size == 196730);
    CHECK(hash_bytes(UINT32_C(0x811c9dc5), bmp, encoded.size) == EXPECTED_BMP_FNV);
    CHECK(bmp[10] == 122 && bmp[11] == 0 && bmp[22] == 192 && bmp[23] == 0);
    const uint8_t bottom_left[4] = {251,0,0,255}, top_left[4] = {0,0,251,255};
    CHECK(memcmp(bmp + 122, bottom_left, 4) == 0);
    CHECK(memcmp(bmp + 122 + 191u * 1024u, top_left, 4) == 0);
    FILE *file = fopen(path, "wb"); CHECK(file != NULL);
    size_t count = fwrite(bmp, 1, encoded.size, file); int closed = fclose(file);
    CHECK(count == encoded.size && closed == 0);
    file = fopen(path, "rb"); CHECK(file != NULL);
    count = fread(readback, 1, encoded.size, file);
    int extra = fgetc(file), read_error = ferror(file); closed = fclose(file);
    CHECK(count == encoded.size && extra == EOF && !read_error && closed == 0);
    CHECK(memcmp(bmp, readback, encoded.size) == 0);
    printf("RGBA FNV-1a32=%08lx, BMP FNV-1a32=%08lx, BMP bytes=196730\n",
           (unsigned long)rgba_hash, (unsigned long)EXPECTED_BMP_FNV);
    free(source); free(saved_source); free(pixels); free(packed_source);
    free(packed_pixels); free(bmp); free(readback);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: bitmap_background_test OUTPUT.bmp\n"); return 2; }
    if (!invalid_inputs() || !host_overlaps() || !fixture_and_file(argv[1])) return 1;
    printf("PASS: %u authored checks\n", checks);
    return 0;
}
