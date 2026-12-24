/* Puts a finished new file in the place of an old one, so that a failure never costs the old file.
 * Used for the Quick Save (dev_snapshot.inc): the new one is written beside the old one first. */
#ifndef IVALICE_DEV_REPLACE_FILE_H
#define IVALICE_DEV_REPLACE_FILE_H

#include <stdio.h>

/* 1: `path` is the new file. 0: `path` is as it was, and so is `finished`. */
static inline int dev_replace_file(const char* finished, const char* path) {
    char old_one[4200];
    /* Linux replaces the old file in this one step. Windows refuses when there is one. */
    if (rename(finished, path) == 0) {
        return 1;
    }
    if (snprintf(old_one, sizeof(old_one), "%s.old", path) >= (int)sizeof(old_one)) {
        return 0;
    }
    remove(old_one); /* left behind when the PC went off in the middle of this */
    if (rename(path, old_one) != 0) {
        return 0;
    }
    if (rename(finished, path) != 0) {
        rename(old_one, path);
        return 0;
    }
    remove(old_one);
    return 1;
}

#endif
