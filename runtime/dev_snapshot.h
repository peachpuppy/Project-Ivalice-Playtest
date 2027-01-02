#ifndef IVALICE_DEV_SNAPSHOT_H
#define IVALICE_DEV_SNAPSHOT_H
/* Developer save states (dev_snapshot.inc; docs/DEV_SNAPSHOTS.md).
 *
 * A snapshot is the whole running machine at a frame boundary, taken between two
 * scheduler turns: guest RAM/TCM, both CPUs, every device, the 2D/3D engines,
 * sound, the save chip and the runtime's own scheduler state. Speed caches are
 * not stored; restore invalidates them (the same epoch bump a CP15/WRAMCNT
 * mapping change does) and they refill exactly as in a straight run.
 *
 * One call per module walks its state in a fixed order. The same walk both
 * saves and loads: while saving, dev_snap_blob copies `size` bytes from `data`
 * into the file; while loading, it copies the next section (which must have the
 * same name and size) back into `data`. A missing, renamed or resized section
 * stops the run with a clear message, so a snapshot only loads into the same
 * build that wrote it. Developer tool: not a player save format. */
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* The walker. Modules use only these inline calls, so files that are also linked
 * into small unit tests gain no new link dependency. */
typedef struct DevSnap DevSnap;
struct DevSnap {
    int saving;
    int keep_save; /* player load: keep the in-game save chip contents and save file (dev_save.cpp) */
    void (*blob)(DevSnap*, const char* name, void* data, size_t size);
    size_t (*vblob)(DevSnap*, const char* name, const void* data, size_t size, const void** loaded);
    void (*fail)(const char* why);
};
static inline int dev_snap_saving(const DevSnap* s) { return s->saving; }
static inline void dev_snap_blob(DevSnap* s, const char* name, void* data, size_t size) { s->blob(s, name, data, size); }
/* Variable-size section. Saving: writes size bytes from data (returns size).
 * Loading: returns the stored size and sets *loaded to bytes that stay valid
 * until the load ends; data/size are ignored. */
static inline size_t dev_snap_vblob(DevSnap* s, const char* name, const void* data, size_t size, const void** loaded) {
    return s->vblob(s, name, data, size, loaded);
}
static inline void dev_snap_fail(DevSnap* s, const char* why) { s->fail(why); }
/* Existing states use the original field labels even when a counter gets a clearer name. */
#define DEV_SNAP_NAMED(s, label, value) dev_snap_blob((s), (label), &(value), sizeof(value))
#define DEV_SNAP(s, value) dev_snap_blob((s), #value, &(value), sizeof(value))

/* Module walks (each in its own source file). */
void dev_video_snapshot(DevSnap*);    /* dev_video.cpp: video clock and adapter registers */
uint32_t dev_video_snapshot_display(void);
void dev_video_snapshot_loaded(uint32_t display); /* dev_video.cpp: frame samples after a load */
int dev_video_restored_request(void); /* the page the next picture was asked for when the state was saved, or 0 */
void dev_video_backend_snapshot(DevSnap*); /* dev_snapshot_video.cpp: VRAM/palette/OAM, both 2D engines */
void dev_geometry_snapshot(DevSnap*); /* dev_geometry.cpp: 3D engine and its finished frame (stub: nothing) */
void dev_audio_snapshot(DevSnap*);    /* dev_audio.cpp: sound registers, mixer channels */
struct DevSave;
void dev_save_snapshot(struct DevSave*, DevSnap*); /* dev_save.cpp: EEPROM chip and file */
#ifdef __cplusplus
}
#endif
#endif
