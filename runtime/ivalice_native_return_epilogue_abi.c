/* Native boundary only: include the bound upstream ABI here, not in verifier. */
#include "runtime_arm.h"
#include "ivalice_native_return_epilogue_abi.h"
unsigned ivn_return_epilogue_flat_timing(void)
{
    /* ITCM/DTCM requests cost1; with classifier inactive every other request
     * takes the checked cost1 slow hook. Read actual state; never repair it. */
    return g_cp15_class_ready==0;
}
