/* Literal synthetic oracle: input, N/Z result, nonzero edge. */
static const uint32_t classification_oracle[6][3] = {
    {0u, 0x40000000u, 0u},
    {1u, 0u, 1u},
    {0x7fffffffu, 0u, 1u},
    {0x80000000u, 0x80000000u, 1u},
    {0xffffffffu, 0x80000000u, 1u},
    {0x13579bdfu, 0u, 1u}
};
