/* Invented batch stub. No native game runtime, banks or private inputs. */
#include <stddef.h>
static int ivn_caller_decision_batch(int argc,char **argv)
{
    return argc==1 && argv && argv[0] && argv[1]==NULL?23:24;
}
#include "caller_decision_entry.inc"
