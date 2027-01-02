#ifndef IVALICE_DEV_STATE_REFUSAL_H
#define IVALICE_DEV_STATE_REFUSAL_H
/* What F8 says when it cannot load the saved state (dev_snapshot.inc). */
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const char dev_state_none[] = "no saved state";

/* `open_error`: errno after fopen failed. Only a file that is not there means that nothing was saved. */
static inline const char* dev_state_open_reason(int open_error) {
    return open_error == ENOENT ? dev_state_none
                                : "the state file cannot be opened (another program may be using it)";
}

/* Says how to carry on: the in-game save is untouched, and a campaign continues from it. */
static inline void dev_state_refusal(char* message, size_t capacity, const char* reason) {
    const char* next = strcmp(reason, dev_state_none) == 0
        ? " yet (save one first)"
        : ". Your in-game save is not affected: to continue your campaign, use Load on the title screen.";
    snprintf(message, capacity, "Cannot load the state: %s%s", reason, next);
}
#endif
