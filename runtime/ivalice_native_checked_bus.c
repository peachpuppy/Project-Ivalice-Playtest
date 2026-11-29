/* Project-owned check of external ABI declarations; no bus implementation. */
#include "runtime_arm.h"
#include "ivalice_native_checked_bus.h"

unsigned ivn_checked_bus_inert(void) {
    /* Classifier limits/masks may be arbitrary: data==NULL is the header's
     * definitive non-fast-servable condition. Check BOTH CPU WRAM views too.
     * Never reset or repair a window to make a candidate pass preflight. */
    return !g_busf_main.data && !g_busf_itcm.data && !g_busf_dtcm.data &&
        !g_busf_wram_lo[0].data && !g_busf_wram_lo[1].data &&
        !g_busf_wram_hi[0].data && !g_busf_wram_hi[1].data;
}
