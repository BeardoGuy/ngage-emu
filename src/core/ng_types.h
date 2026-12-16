/* ngage-emu: common types.
 * Portable C99. The core never assumes host endianness: guest memory is
 * always assembled byte by byte (the N-Gage runs little-endian). */
#ifndef NG_TYPES_H
#define NG_TYPES_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

#define NG_UNUSED(x) ((void)(x))

static inline u32 ng_ror32(u32 v, unsigned n)
{
    n &= 31u;
    return n ? (v >> n) | (v << (32u - n)) : v;
}

static inline int ng_popcount16(u32 v)
{
    int n = 0;
    v &= 0xFFFFu;
    while (v) {
        v &= v - 1u;
        n++;
    }
    return n;
}

static inline u32 ng_rd32le(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void ng_wr32le(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

#endif
