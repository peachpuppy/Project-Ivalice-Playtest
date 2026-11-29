/* Default-OFF, separate exact-token entry. Metadata tools never invoke this. */
#ifndef IVNE_APPROVED_RUN
#define IVNE_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNE_APPROVED_RUN && !defined(IVNE_ENTRY_TOKEN)
#error "A future run-enabled image requires its exact manifest token"
#endif
static int (*volatile ivne_linked_batch)(int,char**) = ivn_return_epilogue_batch;
int main(int argc,char **argv)
{
#if IVNE_APPROVED_RUN
    if (argc != 3 || strcmp(argv[1], "--reviewed-return-epilogue-batch") ||
        strcmp(argv[2], IVNE_ENTRY_TOKEN)) {
        fputs("RETURN_EPILOGUE_ENTRY_REFUSED manifest-token\n", stderr); return 86;
    }
    return ivne_linked_batch(1, argv);
#else
    (void)argc; (void)argv;
    if (!ivne_linked_batch) return 2;
    fputs("RETURN_EPILOGUE_PREPARED_NOTRUN gate=disabled\n", stderr); return 86;
#endif
}
