#ifndef IVALICE_STAGED_FRAME_BMP_H
#define IVALICE_STAGED_FRAME_BMP_H

#include <stddef.h>
#include <stdint.h>

/* Original staged code; no renderer, game, or third-party implementation. */
typedef struct FrameRgba8 {
    const uint8_t *pixels;
    size_t length;
    uint32_t width;
    uint32_t height;
    size_t stride;
} FrameRgba8;

typedef enum FrameBmpStatus {
    FRAME_BMP_OK = 0,
    FRAME_BMP_INVALID_ARGUMENT,
    FRAME_BMP_OVERFLOW,
    FRAME_BMP_BUFFER_TOO_SMALL,
    FRAME_BMP_OVERLAP
} FrameBmpStatus;

typedef struct FrameBmpResult {
    FrameBmpStatus status;
    size_t size; /* Exact BMP bytes on success; zero on failure. */
} FrameBmpResult;

/*
 * pixels: top row first, left to right, four bytes R,G,B,A per pixel.
 * Channels are straight (not premultiplied), 8-bit sRGB with linear alpha.
 * width/height: 1..INT32_MAX. stride >= width*4, in bytes; padding is ignored.
 * length must cover (height-1)*stride + width*4; last-row padding is optional.
 * Every supplied pointer/length must describe actual live storage. This API
 * cannot prove allocation extent or defend against concurrent mutation.
 *
 * Output: 14-byte BMP file header + 108-byte BITMAPV4HEADER, little-endian,
 * BI_BITFIELDS, 32 bits/pixel, explicit RGBA masks, sRGB, positive height.
 * Pixel bytes are B,G,R,A, bottom row first. Alpha is preserved exactly.
 * There is no scaling, color conversion, compression, or row padding.
 * BMP total size must fit both size_t and uint32_t.
 */
FrameBmpResult frame_bmp_size(const FrameRgba8 *frame);

/*
 * Writes exactly result.size bytes; leaves capacity beyond that untouched.
 * Rejects overlap of the written output span with the complete declared input
 * span or the frame descriptor. All failures leave input and output untouched.
 * The source must remain stable throughout the call. No file I/O is performed.
 */
FrameBmpResult frame_bmp_encode(const FrameRgba8 *frame,
                                uint8_t *output, size_t capacity);

#endif
