#include "frame_bmp.h"

#include <limits.h>
#include <string.h>

#define FRAME_BMP_HEADER_SIZE 122u

static FrameBmpResult result(FrameBmpStatus status, size_t size)
{
    FrameBmpResult value = {status, size};
    return value;
}

static int multiply_size(size_t a, size_t b, size_t *out)
{
    if (b != 0 && a > SIZE_MAX / b) return 0;
    *out = a * b;
    return 1;
}

static FrameBmpResult layout(const FrameRgba8 *frame, size_t *row_size)
{
    size_t prefix, required, image_size;
    if (!frame || !frame->pixels || !frame->width || !frame->height ||
        frame->width > INT32_MAX || frame->height > INT32_MAX)
        return result(FRAME_BMP_INVALID_ARGUMENT, 0);
    if (!multiply_size((size_t)frame->width, 4u, row_size))
        return result(FRAME_BMP_OVERFLOW, 0);
    if (frame->stride < *row_size)
        return result(FRAME_BMP_INVALID_ARGUMENT, 0);
    if (!multiply_size(*row_size, frame->height, &image_size) ||
        image_size > SIZE_MAX - FRAME_BMP_HEADER_SIZE ||
        image_size > UINT32_MAX - FRAME_BMP_HEADER_SIZE)
        return result(FRAME_BMP_OVERFLOW, 0);
    if (!multiply_size((size_t)frame->height - 1u, frame->stride, &prefix) ||
        prefix > SIZE_MAX - *row_size)
        return result(FRAME_BMP_OVERFLOW, 0);
    required = prefix + *row_size;
    if (frame->length < required)
        return result(FRAME_BMP_BUFFER_TOO_SMALL, 0);
    return result(FRAME_BMP_OK, FRAME_BMP_HEADER_SIZE + image_size);
}

static void write16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static void write32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static int overlaps(const void *a, size_t a_size, const void *b, size_t b_size)
{
    uintptr_t a_address = (uintptr_t)a;
    uintptr_t b_address = (uintptr_t)b;
    /* Subtraction avoids overflowing an end-address calculation. uintptr_t
       and flat address ordering are supported by the Windows/Linux targets. */
    if (a_address <= b_address)
        return (uintmax_t)(b_address - a_address) < (uintmax_t)a_size;
    return (uintmax_t)(a_address - b_address) < (uintmax_t)b_size;
}

FrameBmpResult frame_bmp_size(const FrameRgba8 *frame)
{
    size_t row_size;
    return layout(frame, &row_size);
}

FrameBmpResult frame_bmp_encode(const FrameRgba8 *frame,
                                uint8_t *output, size_t capacity)
{
    size_t row_size;
    FrameBmpResult size = layout(frame, &row_size);
    if (size.status != FRAME_BMP_OK) return size;
    if (!output) return result(FRAME_BMP_INVALID_ARGUMENT, 0);
    if (capacity < size.size) return result(FRAME_BMP_BUFFER_TOO_SMALL, 0);
    if (overlaps(output, size.size, frame->pixels, frame->length) ||
        overlaps(output, size.size, frame, sizeof(*frame)))
        return result(FRAME_BMP_OVERLAP, 0);

    memset(output, 0, FRAME_BMP_HEADER_SIZE);
    output[0] = 'B'; output[1] = 'M';
    write32(output + 2, (uint32_t)size.size);
    write32(output + 10, FRAME_BMP_HEADER_SIZE);
    write32(output + 14, 108u);
    write32(output + 18, frame->width);
    write32(output + 22, frame->height);
    write16(output + 26, 1u);
    write16(output + 28, 32u);
    write32(output + 30, 3u);
    write32(output + 34, (uint32_t)(size.size - FRAME_BMP_HEADER_SIZE));
    write32(output + 54, UINT32_C(0x00ff0000));
    write32(output + 58, UINT32_C(0x0000ff00));
    write32(output + 62, UINT32_C(0x000000ff));
    write32(output + 66, UINT32_C(0xff000000));
    write32(output + 70, UINT32_C(0x73524742));

    for (uint32_t y = 0; y < frame->height; ++y) {
        const uint8_t *in = frame->pixels + (size_t)y * frame->stride;
        uint8_t *out = output + FRAME_BMP_HEADER_SIZE +
                       ((size_t)frame->height - 1u - y) * row_size;
        for (uint32_t x = 0; x < frame->width; ++x) {
            out[0] = in[2]; out[1] = in[1];
            out[2] = in[0]; out[3] = in[3];
            in += 4; out += 4;
        }
    }
    return size;
}
