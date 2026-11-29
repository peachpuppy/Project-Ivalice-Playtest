/* Default OFF. A compiled exact-token entry is distinct from invocation authority. */
#ifndef IVNCD_APPROVED_RUN
#define IVNCD_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNCD_APPROVED_RUN && !defined(IVNCD_ENTRY_TOKEN)
#error "A guarded caller image requires its exact manifest token"
#endif
static int (*volatile ivncd_linked_batch)(int,char**) = ivn_caller_decision_batch;
int main(int argc,char **argv)
{
#if IVNCD_APPROVED_RUN
    if(argc!=3 || strcmp(argv[1],"--reviewed-caller-decision-batch") ||
       !strcmp(IVNCD_ENTRY_TOKEN,"disabled") || strcmp(argv[2],IVNCD_ENTRY_TOKEN))return 64;
    char *fixed[2]={argv[0],NULL};
    return ivncd_linked_batch(1,fixed);
#else
    (void)argc;(void)argv;(void)ivncd_linked_batch;
    return 64;
#endif
}
