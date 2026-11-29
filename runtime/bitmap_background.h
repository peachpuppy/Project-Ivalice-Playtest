#ifndef IVALICE_STAGED_BITMAP_BACKGROUND_H
#define IVALICE_STAGED_BITMAP_BACKGROUND_H

#include <stddef.h>
#include <stdint.h>

typedef struct BitmapBackgroundInput {
    const uint8_t *pixels;
    size_t length;
    size_t stride;
    uint16_t backdrop;
} BitmapBackgroundInput;

typedef struct BitmapBackgroundOutput {
    uint8_t *pixels;
    size_t length;
    size_t stride;
} BitmapBackgroundOutput;

typedef enum BitmapBackgroundStatus {
    BITMAP_BACKGROUND_OK = 0,
    BITMAP_BACKGROUND_INVALID,
    BITMAP_BACKGROUND_OVERFLOW,
    BITMAP_BACKGROUND_SHORT_BUFFER,
    BITMAP_BACKGROUND_OVERLAP
} BitmapBackgroundStatus;

/* Original authored subset; not a DS device/renderer equivalence claim.
 * Source: 256x256 top-down little-endian RGB555 words, bit15 coverage.
 * R=bits0..4, G=5..9, B=10..14. stride>=512, length>=255*stride+512.
 * Backdrop is RGB555 with bit15 clear. The identity crop is 256x192.
 * Destination: top-down RGBA8, stride>=1024, length>=191*stride+1024.
 * All alpha=255. Covered source wins; uncovered source uses backdrop.
 * Each 5-bit channel c becomes (c<<3)|(c>>3), maximum251 (pinned transfer).
 * Pixels, row padding and descriptors must describe stable live allocations;
 * all four declared host spans must be pairwise disjoint. Pointer-range checks
 * assume flat Windows/Linux uintptr_t addresses; allocation truth is caller-owned.
 * Failure changes nothing. Success writes only1024 bytes per destination row.
 * No allocation, I/O, hidden state, register state or guest execution is involved.
 */
BitmapBackgroundStatus bitmap_background_render(
    const BitmapBackgroundInput *input, const BitmapBackgroundOutput *output);

#endif
