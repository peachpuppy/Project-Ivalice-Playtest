/* Default-OFF, separate exact-token entry. Metadata tools never invoke this. */
#ifndef IVNR_APPROVED_RUN
#define IVNR_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNR_APPROVED_RUN && !defined(IVNR_ENTRY_TOKEN)
#error "A future run-enabled image requires its exact manifest token"
#endif
static int (*volatile ivnr_linked_batch)(int,char**) = ivn_result_classification_batch;
int main(int argc,char **argv)
{
#if IVNR_APPROVED_RUN
    if (argc != 3 || strcmp(argv[1], "--reviewed-result-classification-batch") ||
        strcmp(argv[2], IVNR_ENTRY_TOKEN)) {
        fputs("RESULT_CLASSIFICATION_ENTRY_REFUSED manifest-token\n", stderr); return 86;
    }
    return ivnr_linked_batch(1, argv);
#else
    (void)argc; (void)argv;
    if (!ivnr_linked_batch) return 2;
    fputs("RESULT_CLASSIFICATION_PREPARED_NOTRUN gate=disabled\n", stderr); return 86;
#endif
}
