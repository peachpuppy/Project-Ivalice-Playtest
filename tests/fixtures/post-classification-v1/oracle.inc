/* Literal pre-execution authored oracle; modeled timing, not DS hardware. */
static const uint32_t post_compare_oracle[][2]={
    {0x00000000u,0x60000000u},{0x00000001u,0x20000000u},
    {0x7fffffffu,0x20000000u},{0x80000000u,0xa0000000u},
    {0xffffffffu,0xa0000000u}};
static const uint32_t post_path_oracle[][4]={
    /* steps, cycles from input19, compiled from input43, path from c20f4d84 */
    {2,21,45,0x72134cb8u},{10,29,53,0x6a47cf90u},
    {11,30,54,0xa1ec4a60u},{13,32,56,0x1a0256d0u},
    {14,33,57,0x584ff820u}};
