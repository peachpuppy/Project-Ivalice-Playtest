/* What F8 says when there is no saved state, and when there is one that cannot be opened. */
#include "dev_state_refusal.h"

#include <stdlib.h>

static void check(int ok, const char* what) {
    if (!ok) {
        fprintf(stderr, "state refusal failed: %s\n", what);
        exit(EXIT_FAILURE);
    }
}

int main(void) {
    char message[256];

    errno = 0;
    FILE* file = fopen("dev_state_refusal_test.there-is-no-such-file", "rb");
    const int missing = errno;
    check(!file, "the file must not exist");
    dev_state_refusal(message, sizeof(message), dev_state_open_reason(missing));
    check(!strcmp(message, "Cannot load the state: no saved state yet (save one first)"), message);

    dev_state_refusal(message, sizeof(message), dev_state_open_reason(EACCES)); /* locked by another program */
    check(!strcmp(message, "Cannot load the state: the state file cannot be opened (another program may be using it). "
                           "Your in-game save is not affected: to continue your campaign, use Load on the title "
                           "screen."), message);

    dev_state_refusal(message, sizeof(message), "the state file is damaged");
    check(!strncmp(message, "Cannot load the state: the state file is damaged. Your in-game save", 67), message);

    puts("state refusal checks passed");
    return 0;
}
