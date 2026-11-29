/* Isolate one pinned upstream header's GNU spelling of the host TSC intrinsic.
 * No guest timing/hardware behavior is substituted. */
#ifdef _MSC_VER
#include <intrin.h>
#define __builtin_ia32_rdtsc __rdtsc
#endif
