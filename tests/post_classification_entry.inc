/* Default-OFF, separate exact-token entry. Metadata tools never invoke this. */
#ifndef IVNP_APPROVED_RUN
#define IVNP_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNP_APPROVED_RUN && !defined(IVNP_ENTRY_TOKEN)
#error "A future run-enabled image requires its exact manifest token"
#endif
static int (*volatile ivnp_linked_batch)(int,char**) = ivn_post_classification_batch;
int main(int argc,char **argv)
{
#if IVNP_APPROVED_RUN
    if (argc != 3 || strcmp(argv[1], "--reviewed-post-classification-batch") ||
        strcmp(argv[2], IVNP_ENTRY_TOKEN)) {
        fputs("POST_CLASSIFICATION_ENTRY_REFUSED manifest-token\n", stderr); return 86;
    }
    return ivnp_linked_batch(1, argv);
#else
    (void)argc; (void)argv;
    if (!ivnp_linked_batch) return 2;
    fputs("POST_CLASSIFICATION_PREPARED_NOTRUN gate=disabled\n", stderr); return 86;
#endif
}
