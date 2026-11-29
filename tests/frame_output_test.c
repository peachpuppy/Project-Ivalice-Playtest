#include "frame_bmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(condition) do { \
    ++checks; \
    if (!(condition)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
        return 0; \
    } \
} while (0)

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t checksum(const uint8_t *p, size_t length)
{
    uint32_t hash = UINT32_C(0x811c9dc5);
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ p[i]) * UINT32_C(0x01000193);
    return hash;
}

static int small_frame(void)
{
    uint8_t pixels[20] = {
        1,2,3,4, 10,20,30,40, 0xde,0xad,0xbe,0xef,
        50,60,70,80, 90,100,110,120
    };
    const uint8_t expected[16] = {
        70,60,50,80, 110,100,90,120, 3,2,1,4, 30,20,10,40
    };
    uint8_t original[20], output[140];
    FrameRgba8 frame = {pixels, sizeof(pixels), 2, 2, 12};
    FrameRgba8 original_frame = frame;
    FrameBmpResult size = frame_bmp_size(&frame);
    memcpy(original, pixels, sizeof(pixels));
    memset(output, 0xa5, sizeof(output));
    CHECK(size.status == FRAME_BMP_OK && size.size == 138);
    FrameBmpResult encoded = frame_bmp_encode(&frame, output + 1, 138);
    CHECK(encoded.status == FRAME_BMP_OK && encoded.size == size.size);
    const uint8_t *bmp = output + 1;
    CHECK(bmp[0] == 'B' && bmp[1] == 'M');
    CHECK(read32(bmp + 2) == 138 && read32(bmp + 10) == 122);
    CHECK(read32(bmp + 6) == 0 && read32(bmp + 14) == 108);
    CHECK(read32(bmp + 18) == 2 && read32(bmp + 22) == 2);
    CHECK(bmp[26] == 1 && bmp[27] == 0 && bmp[28] == 32 && bmp[29] == 0);
    CHECK(read32(bmp + 30) == 3 && read32(bmp + 34) == 16);
    CHECK(read32(bmp + 38) == 0 && read32(bmp + 42) == 0);
    CHECK(read32(bmp + 46) == 0 && read32(bmp + 50) == 0);
    CHECK(read32(bmp + 54) == UINT32_C(0x00ff0000));
    CHECK(read32(bmp + 58) == UINT32_C(0x0000ff00));
    CHECK(read32(bmp + 62) == UINT32_C(0x000000ff));
    CHECK(read32(bmp + 66) == UINT32_C(0xff000000));
    CHECK(read32(bmp + 70) == UINT32_C(0x73524742));
    for (size_t i = 74; i < 122; ++i) CHECK(bmp[i] == 0);
    CHECK(memcmp(bmp + 122, expected, sizeof(expected)) == 0);
    CHECK(memcmp(pixels, original, sizeof(pixels)) == 0);
    CHECK(memcmp(&frame, &original_frame, sizeof(frame)) == 0);
    CHECK(output[0] == 0xa5 && output[139] == 0xa5);
    return 1;
}

static int rejected(const FrameRgba8 *frame, FrameBmpStatus expected,
                    size_t capacity, int null_output)
{
    uint8_t output[256], saved[256];
    memset(output, 0x5a, sizeof(output));
    memcpy(saved, output, sizeof(output));
    FrameBmpResult encoded = frame_bmp_encode(frame, null_output ? NULL : output, capacity);
    CHECK(encoded.status == expected && encoded.size == 0);
    CHECK(memcmp(output, saved, sizeof(output)) == 0);
    return 1;
}

static int invalid_frames(void)
{
    uint8_t pixels[20], saved[20];
    memset(pixels, 0x3c, sizeof(pixels));
    memcpy(saved, pixels, sizeof(pixels));
    FrameRgba8 valid = {pixels, sizeof(pixels), 2, 2, 12};
    FrameRgba8 bad = valid;
    CHECK(rejected(NULL, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    CHECK(frame_bmp_size(NULL).status == FRAME_BMP_INVALID_ARGUMENT);
    bad.pixels = NULL;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.width = 0;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.height = 0;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.width = UINT32_MAX;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.height = UINT32_MAX;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.stride = 7;
    CHECK(rejected(&bad, FRAME_BMP_INVALID_ARGUMENT, 256, 0));
    bad = valid; bad.length = 19;
    CHECK(rejected(&bad, FRAME_BMP_BUFFER_TOO_SMALL, 256, 0));
    bad = valid; bad.width = 1; bad.height = 3; bad.stride = SIZE_MAX;
    CHECK(rejected(&bad, FRAME_BMP_OVERFLOW, 256, 0));
    bad = valid; bad.width = 1; bad.stride = SIZE_MAX - 1;
    CHECK(rejected(&bad, FRAME_BMP_OVERFLOW, 256, 0));
    bad = valid; bad.width = UINT32_C(1073741824); bad.height = 1; bad.stride = SIZE_MAX;
    CHECK(rejected(&bad, FRAME_BMP_OVERFLOW, 256, 0));
    CHECK(rejected(&valid, FRAME_BMP_BUFFER_TOO_SMALL, 137, 0));
    CHECK(rejected(&valid, FRAME_BMP_INVALID_ARGUMENT, 256, 1));
    CHECK(memcmp(pixels, saved, sizeof(pixels)) == 0);
    return 1;
}

static int overlap_and_edges(void)
{
    uint8_t storage[300], saved[300];
    memset(storage, 0x27, sizeof(storage));
    FrameRgba8 frame = {storage + 130, 4, 1, 1, 4};
    memcpy(saved, storage, sizeof(storage));
    FrameBmpResult encoded = frame_bmp_encode(&frame, storage + 100, 126);
    CHECK(encoded.status == FRAME_BMP_OVERLAP && encoded.size == 0);
    CHECK(memcmp(storage, saved, sizeof(storage)) == 0);
    frame.pixels = storage; frame.length = 150;
    encoded = frame_bmp_encode(&frame, storage + 4, 126);
    CHECK(encoded.status == FRAME_BMP_OVERLAP && encoded.size == 0);
    CHECK(memcmp(storage, saved, sizeof(storage)) == 0);

    /* The descriptor itself is protected, even when pixels are separate. */
    union { FrameRgba8 descriptor; uint8_t bytes[256]; } descriptor_storage;
    memset(&descriptor_storage, 0, sizeof(descriptor_storage));
    descriptor_storage.descriptor = (FrameRgba8){storage, 4, 1, 1, 4};
    uint8_t descriptor_saved[sizeof(descriptor_storage)];
    memcpy(descriptor_saved, &descriptor_storage, sizeof(descriptor_storage));
    encoded = frame_bmp_encode(&descriptor_storage.descriptor, descriptor_storage.bytes, 256);
    CHECK(encoded.status == FRAME_BMP_OVERLAP && encoded.size == 0);
    CHECK(memcmp(&descriptor_storage, descriptor_saved, sizeof(descriptor_storage)) == 0);

    /* Adjacent buffers are allowed; a 1-row view never uses its huge stride. */
    frame = (FrameRgba8){storage, 4, 1, 1, SIZE_MAX};
    encoded = frame_bmp_encode(&frame, storage + 4, 126);
    CHECK(encoded.status == FRAME_BMP_OK && encoded.size == 126);
    CHECK(memcmp(storage, saved, 4) == 0);
    CHECK(storage[130] == 0x27);
    return 1;
}

static int write_fixture(const char *path)
{
    enum { WIDTH = 256, HEIGHT = 192, INPUT_SIZE = WIDTH * HEIGHT * 4 };
    uint8_t *pixels = malloc(INPUT_SIZE);
    uint8_t *output = malloc(196730);
    uint8_t *readback = malloc(196730);
    if (!pixels || !output || !readback) {
        free(pixels); free(output); free(readback);
        fprintf(stderr, "fixture allocation failed\n");
        return 0;
    }
    for (unsigned y = 0; y < HEIGHT; ++y) {
        for (unsigned x = 0; x < WIDTH; ++x) {
            size_t offset = ((size_t)y * WIDTH + x) * 4;
            pixels[offset] = (uint8_t)x;
            pixels[offset + 1] = (uint8_t)(y * 255u / 191u);
            pixels[offset + 2] = (uint8_t)(x ^ y);
            pixels[offset + 3] = 255;
        }
    }
    uint32_t before = checksum(pixels, INPUT_SIZE);
    FrameRgba8 frame = {pixels, INPUT_SIZE, WIDTH, HEIGHT, WIDTH * 4};
    FrameBmpResult encoded = frame_bmp_encode(&frame, output, 196730);
    CHECK(encoded.status == FRAME_BMP_OK && encoded.size == 196730);
    CHECK(checksum(pixels, INPUT_SIZE) == before);
    CHECK(read32(output + 18) == WIDTH && read32(output + 22) == HEIGHT);
    CHECK(read32(output + 2) == 196730 && read32(output + 34) == INPUT_SIZE);
    CHECK(checksum(output, encoded.size) == UINT32_C(0x2bb71719));
    const unsigned points[5][2] = {{0,0}, {255,0}, {0,191}, {255,191}, {127,95}};
    for (unsigned i = 0; i < 5; ++i) {
        unsigned x = points[i][0], y = points[i][1];
        size_t position = 122 + ((size_t)(191u - y) * WIDTH + x) * 4;
        CHECK(output[position] == (uint8_t)(x ^ y));
        CHECK(output[position + 1] == (uint8_t)(y * 255u / 191u));
        CHECK(output[position + 2] == (uint8_t)x && output[position + 3] == 255);
    }
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    size_t count = fwrite(output, 1, encoded.size, file);
    int closed = fclose(file);
    CHECK(count == encoded.size && closed == 0);
    file = fopen(path, "rb");
    CHECK(file != NULL);
    count = fread(readback, 1, encoded.size, file);
    int extra = fgetc(file);
    int read_error = ferror(file);
    closed = fclose(file);
    CHECK(count == encoded.size && extra == EOF && !read_error && closed == 0);
    CHECK(memcmp(readback, output, encoded.size) == 0);
    printf("authored BMP: 256x192, 196730 bytes, FNV-1a32=2bb71719\n");
    free(pixels); free(output); free(readback);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: frame_output_test OUTPUT.bmp\n");
        return 2;
    }
    if (!small_frame() || !invalid_frames() || !overlap_and_edges() || !write_fixture(argv[1]))
        return 1;
    printf("PASS: %u authored checks\n", checks);
    return 0;
}
