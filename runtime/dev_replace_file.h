/* Puts a finished new file in the place of an old one, so that a failure never costs the old file.
 * Used for the Quick Save (dev_snapshot.inc): the new one is written beside the old one first. */
#ifndef IVALICE_DEV_REPLACE_FILE_H
#define IVALICE_DEV_REPLACE_FILE_H

#include <stdio.h>
#ifdef _WIN32
#ifdef __cplusplus
extern "C" {
#endif
__declspec(dllimport) unsigned long __stdcall GetFileAttributesA(const char*);
__declspec(dllimport) int __stdcall SetFileAttributesA(const char*, unsigned long); /* as in <windows.h> */
__declspec(dllimport) int __stdcall MoveFileExA(const char*, const char*, unsigned long);
#ifdef __cplusplus
}
#endif

static inline int dev_regular_backup(const char* path) {
    const unsigned long directory_or_link = 0x10 | 0x400; /* FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT */
    const unsigned long attributes = GetFileAttributesA(path);
    return (attributes & directory_or_link) == 0; /* Invalid attributes have every bit set. */
}
#else
#include <sys/stat.h>
#include <unistd.h>

/* The old name belongs to recovery only when it names a regular file itself. */
static inline int dev_regular_backup(const char* path) {
    struct stat info;
    return lstat(path, &info) == 0 && S_ISREG(info.st_mode);
}
#endif

/* Windows does not delete a file that is marked read-only, as a copy from a backup can be. */
static inline void dev_delete_file(const char* path) {
    if (!dev_regular_backup(path)) {
        return;
    }
#ifdef _WIN32
    const unsigned long normal = 0x80; /* FILE_ATTRIBUTE_NORMAL */
    SetFileAttributesA(path, normal);
    remove(path);
#else
    unlink(path);
#endif
}

/* If power failed between the two Windows renames, the backup may be the only file left. */
static inline void dev_bring_back_old_file(const char* path) {
    char old_one[4200];
    const int length = snprintf(old_one, sizeof(old_one), "%s.old", path);
    if (length <= 0 || (size_t)length >= sizeof(old_one) || !dev_regular_backup(old_one)) {
        return;
    }
#ifdef _WIN32
    /* Windows rename refuses to replace an existing file, even when we cannot open it. */
    rename(old_one, path);
#else
    /* A failed read does not prove absence. link creates the name only when it is free.
     * Filesystems without hard links keep the backup for manual recovery. */
    if (link(old_one, path) == 0) {
        unlink(old_one);
    }
#endif
}

/* Returns 1 after installing the new state. On failure the caller still owns the finished file. */
static inline int dev_replace_file(const char* finished, const char* path) {
    char old_one[4200];
    const int length = snprintf(old_one, sizeof(old_one), "%s.old", path);
    const int fits = length > 0 && (size_t)length < sizeof(old_one);
    /* Linux replaces the old file in this one step. Windows refuses when there is one. */
    if (rename(finished, path) == 0) {
        if (fits) {
            dev_delete_file(old_one); /* of an earlier attempt, and older than the new file */
        }
        return 1;
    }
    dev_bring_back_old_file(path); /* it may be the only one there is, so it must not be deleted here */
#ifndef _WIN32
    /* POSIX rename already tried to replace the destination. Keep both files if recovery failed. */
    return 0;
#else
    if (!fits) {
        return 0;
    }
    /* Don't spend the backup to find out whether the current state can be replaced.
     * A file can be readable while another program prevents it from being renamed. */
    FILE* current = fopen(path, "rb");
    if (!current) {
        return 0;
    }
    fclose(current);
    const unsigned long replace_existing = 1; /* MOVEFILE_REPLACE_EXISTING */
    if (MoveFileExA(finished, path, replace_existing)) {
        dev_delete_file(old_one);
        return 1;
    }
    /* Windows can move a read-only file aside. Its rename leaves an existing backup alone. */
    if (rename(path, old_one) != 0) {
        return 0;
    }
    if (rename(finished, path) != 0) {
        rename(old_one, path);
        return 0;
    }
    dev_delete_file(old_one);
    return 1;
#endif
}

#endif
