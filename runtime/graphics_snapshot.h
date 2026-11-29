#ifndef IVALICE_GRAPHICS_SNAPSHOT_H
#define IVALICE_GRAPHICS_SNAPSHOT_H
#include "ivalice_native_journal.h"

typedef struct IvnRgb555SnapshotRequest {
    uint32_t cpu, guest;
    size_t length, stride;
    uint16_t backdrop;
} IvnRgb555SnapshotRequest;

typedef struct IvnRgb555Snapshot {
    uint8_t pixels[131072];
    uint16_t backdrop;
} IvnRgb555Snapshot;

typedef enum IvnRgb555SnapshotStatus {
    IVN_RGB555_OK = 0,
    IVN_RGB555_INVALID,
    IVN_RGB555_OVERFLOW,
    IVN_RGB555_SHORT_SOURCE,
    IVN_RGB555_MAPPING,
    IVN_RGB555_UNREADABLE,
    IVN_RGB555_UNKNOWN,
    IVN_RGB555_OVERLAP
} IvnRgb555SnapshotStatus;

/* Authored fixed-format capture, NOT a DS display/mapping claim.
 * 256x256 top-down LE RGB555, bit15 coverage; even guest/stride, stride>=512.
 * length>=255*stride+512; declared guest end may equal 2^32, never exceed it.
 * One unambiguous CPU map and region cover needed extent. Only pixel bytes
 * need IVN_R/IVN_KNOWN; padding is skipped. All 256 rows are validated.
 * Caller supplies truthful live object/allocation extents and stable storage
 * throughout capture. Checks cannot prove provenance or synchronization.
 * Output must not alias any declared input storage, including unused journal
 * capacity. All rejection checks precede writes; failure changes nothing.
 * Success writes only pixels/backdrop (no struct padding), retaining no pointers.
 * No execution admission, allocation, I/O, callbacks or budget mutation.
 */
IvnRgb555SnapshotStatus ivn_rgb555_snapshot_copy(
    const IvnWorld *, const IvnEventJournal *,
    const IvnRgb555SnapshotRequest *, IvnRgb555Snapshot *);
#endif
