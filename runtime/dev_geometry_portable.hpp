/* Original compiler adapter for the optional pinned graphics device only. */
#pragma once
#if defined(_MSC_VER) && !defined(__clang__)
#include <bit>
#include <cstdlib>
inline int ivalice_gx_ctz(unsigned long long value){return std::countr_zero(value);}
inline int ivalice_gx_clz(unsigned long long value){return std::countl_zero(value);}
#define __builtin_ctzll(value) ivalice_gx_ctz(value)
#define __builtin_clzll(value) ivalice_gx_clz(value)
#define __builtin_unreachable() std::abort()
#endif
