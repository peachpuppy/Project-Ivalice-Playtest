#include "bitmap_background.h"

typedef struct HostSpan { const void *pointer; size_t length; } HostSpan;

static int span_valid(HostSpan span)
{
    return (uintmax_t)span.length <=
           (uintmax_t)(UINTPTR_MAX - (uintptr_t)span.pointer);
}

static int overlap(HostSpan a, HostSpan b)
{
    uintptr_t left = (uintptr_t)a.pointer, right = (uintptr_t)b.pointer;
    if (left <= right) return (uintmax_t)(right - left) < (uintmax_t)a.length;
    return (uintmax_t)(left - right) < (uintmax_t)b.length;
}

static int required_size(size_t stride, size_t last_row, size_t row_bytes, size_t *size)
{
    if (stride > (SIZE_MAX - row_bytes) / last_row) return 0;
    *size = last_row * stride + row_bytes;
    return 1;
}

BitmapBackgroundStatus bitmap_background_render(
    const BitmapBackgroundInput *input, const BitmapBackgroundOutput *output)
{
    if (!input || !output) return BITMAP_BACKGROUND_INVALID;
    HostSpan spans[4] = {{input, sizeof(*input)}, {output, sizeof(*output)}, {0}, {0}};
    if (!span_valid(spans[0]) || !span_valid(spans[1])) return BITMAP_BACKGROUND_OVERFLOW;
    if (overlap(spans[0], spans[1])) return BITMAP_BACKGROUND_OVERLAP;
    if (!input->pixels || !output->pixels || (input->backdrop & 0x8000u) ||
        input->stride < 512u || output->stride < 1024u)
        return BITMAP_BACKGROUND_INVALID;
    size_t source_size, output_size;
    if (!required_size(input->stride, 255u, 512u, &source_size) ||
        !required_size(output->stride, 191u, 1024u, &output_size))
        return BITMAP_BACKGROUND_OVERFLOW;
    if (input->length < source_size || output->length < output_size)
        return BITMAP_BACKGROUND_SHORT_BUFFER;
    spans[2] = (HostSpan){input->pixels, input->length};
    spans[3] = (HostSpan){output->pixels, output->length};
    if (!span_valid(spans[2]) || !span_valid(spans[3])) return BITMAP_BACKGROUND_OVERFLOW;
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned j = i + 1; j < 4; ++j)
            if (overlap(spans[i], spans[j])) return BITMAP_BACKGROUND_OVERLAP;

    for (size_t y = 0; y < 192u; ++y) {
        const uint8_t *source = input->pixels + y * input->stride;
        uint8_t *destination = output->pixels + y * output->stride;
        for (size_t x = 0; x < 256u; ++x) {
            uint16_t color = (uint16_t)((uint16_t)source[x * 2u] |
                                      ((uint16_t)source[x * 2u + 1u] << 8));
            if (!(color & 0x8000u)) color = input->backdrop;
            unsigned red = color & 31u, green = (color >> 5) & 31u, blue = (color >> 10) & 31u;
            destination[x * 4u] = (uint8_t)((red << 3) | (red >> 3));
            destination[x * 4u + 1u] = (uint8_t)((green << 3) | (green >> 3));
            destination[x * 4u + 2u] = (uint8_t)((blue << 3) | (blue >> 3));
            destination[x * 4u + 3u] = 255;
        }
    }
    return BITMAP_BACKGROUND_OK;
}
