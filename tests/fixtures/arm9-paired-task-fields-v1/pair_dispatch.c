#include "runtime_arm.h"
#include "copy_cpu0_4.h"

static const uint8_t g_validation_copy_cpu0_4__0_bytes[] = {
    0x38u,0x10u,0x9Fu,0xE5u,0x06u,0x00u,0xA0u,0xE1u,0xFCu,0xFBu,0xFFu,0xEBu,
};

static const uint8_t g_validation_copy_cpu0_4__1_bytes[] = {
    0x30u,0x10u,0x9Fu,0xE5u,0x06u,0x00u,0xA0u,0xE1u,0xFBu,0xFBu,0xFFu,0xEBu,
};

static const uint8_t g_validation_copy_cpu0_4__2_bytes[] = {
    0x1Eu,0xFFu,0x2Fu,0xE1u,
};

static const NdsStaticValidation g_validation_copy_cpu0_4__0 = {0x02018000u, 12u, g_validation_copy_cpu0_4__0_bytes, 0, 0u};

static const NdsStaticValidation g_validation_copy_cpu0_4__1 = {0x0201800Cu, 12u, g_validation_copy_cpu0_4__1_bytes, 0, 0u};

static const NdsStaticValidation g_validation_copy_cpu0_4__2 = {0x02018018u, 4u, g_validation_copy_cpu0_4__2_bytes, 0, 0u};

const NdsDispatchEntry g_dispatch_copy_cpu0_4[] = {
    {0x02018000u, 0u, copy_cpu0_4_static_root_0, &g_validation_copy_cpu0_4__0},
    {0x02018004u, 0u, copy_cpu0_4_static_root_0, &g_validation_copy_cpu0_4__0},
    {0x02018008u, 0u, copy_cpu0_4_static_root_0, &g_validation_copy_cpu0_4__0},
    {0x0201800Cu, 0u, copy_cpu0_4_afunc_0201800C, &g_validation_copy_cpu0_4__1},
    {0x02018010u, 0u, copy_cpu0_4_afunc_0201800C, &g_validation_copy_cpu0_4__1},
    {0x02018014u, 0u, copy_cpu0_4_afunc_0201800C, &g_validation_copy_cpu0_4__1},
    {0x02018018u, 0u, copy_cpu0_4_afunc_02018018, &g_validation_copy_cpu0_4__2},
};
const unsigned g_dispatch_copy_cpu0_4_len = 7u;
