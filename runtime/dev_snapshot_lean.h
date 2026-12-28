/* dev_snapshot.inc uses this section for the lean scheduler state.
 * The four pointers from steps onward belong to this process. Keep the
 * addresses installed by rb_setup when loading a state from another run. */
#ifndef IVALICE_DEV_SNAPSHOT_LEAN_H
#define IVALICE_DEV_SNAPSHOT_LEAN_H

#include "dev_region_lean.h"
#include "dev_snapshot.h"
#include <stddef.h>
#include <string.h>

static inline void snapshot_region_lean(DevSnap* snapshot) {
    if (dev_snap_saving(snapshot)) {
        DEV_SNAP(snapshot, ivalice_region_lean_v1);
        return;
    }
    unsigned char saved[sizeof ivalice_region_lean_v1];
    dev_snap_blob(snapshot, "ivalice_region_lean_v1", saved, sizeof(saved));
    memcpy(&ivalice_region_lean_v1, saved, offsetof(IvaliceRegionLean, steps));
}

#endif
