/* ngage-emu: ALU and barrel shifter shared by the ARM and Thumb decoders. */
#ifndef NG_ALU_H
#define NG_ALU_H

#include "arm920t.h"

enum
{
    SH_LSL = 0,
    SH_LSR = 1,
    SH_ASR = 2,
    SH_ROR = 3
};

/* Shift by an immediate amount (0..31) with the ARM special encodings:
 * LSR #0 and ASR #0 mean #32, ROR #0 means RRX. */
static inline u32 alu_shift_imm(int type, u32 v, unsigned amt, int cin, int *cout)
{
    switch (type) {
    case SH_LSL:
        if (amt == 0) {
            *cout = cin;
            return v;
        }
        *cout = (int)((v >> (32u - amt)) & 1u);
        return v << amt;
    case SH_LSR:
        if (amt == 0) {
            *cout = (int)(v >> 31);
            return 0;
        }
        *cout = (int)((v >> (amt - 1u)) & 1u);
        return v >> amt;
    case SH_ASR:
        if (amt == 0) {
            *cout = (int)(v >> 31);
            return (v & 0x80000000u) ? 0xFFFFFFFFu : 0u;
        }
        *cout = (int)((v >> (amt - 1u)) & 1u);
        return (v & 0x80000000u) ? ~(~v >> amt) : v >> amt;
    default:
        if (amt == 0) {
            *cout = (int)(v & 1u);
            return ((u32)cin << 31) | (v >> 1);
        }
        *cout = (int)((v >> (amt - 1u)) & 1u);
        return ng_ror32(v, amt);
    }
}

/* Shift by a register amount: only the bottom byte counts. */
static inline u32 alu_shift_reg(int type, u32 v, u32 amt, int cin, int *cout)
{
    amt &= 0xFFu;
    if (amt == 0) {
        *cout = cin;
        return v;
    }
    switch (type) {
    case SH_LSL:
        if (amt < 32) {
            *cout = (int)((v >> (32u - amt)) & 1u);
            return v << amt;
        }
        *cout = (amt == 32) ? (int)(v & 1u) : 0;
        return 0;
    case SH_LSR:
        if (amt < 32) {
            *cout = (int)((v >> (amt - 1u)) & 1u);
            return v >> amt;
        }
        *cout = (amt == 32) ? (int)(v >> 31) : 0;
        return 0;
    case SH_ASR:
        if (amt < 32) {
            *cout = (int)((v >> (amt - 1u)) & 1u);
            return (v & 0x80000000u) ? ~(~v >> amt) : v >> amt;
        }
        *cout = (int)(v >> 31);
        return (v & 0x80000000u) ? 0xFFFFFFFFu : 0u;
    default:
        if ((amt & 31u) == 0) {
            *cout = (int)(v >> 31);
            return v;
        }
        *cout = (int)((v >> ((amt & 31u) - 1u)) & 1u);
        return ng_ror32(v, amt & 31u);
    }
}

static inline u32 alu_nz(u32 cpsr, u32 r)
{
    cpsr &= ~(PSR_N | PSR_Z);
    if (r & 0x80000000u) {
        cpsr |= PSR_N;
    }
    if (r == 0) {
        cpsr |= PSR_Z;
    }
    return cpsr;
}

/* a + b + carry_in, with full NZCV. */
static inline u32 alu_add(u32 *cpsr, u32 a, u32 b, u32 cin)
{
    u64 wide = (u64)a + (u64)b + (u64)cin;
    u32 r = (u32)wide;
    u32 f = alu_nz(*cpsr, r) & ~(PSR_C | PSR_V);
    if (wide >> 32) {
        f |= PSR_C;
    }
    if (((a ^ r) & (b ^ r)) & 0x80000000u) {
        f |= PSR_V;
    }
    *cpsr = f;
    return r;
}

/* a - b - !carry_in == a + ~b + carry_in (ARM carry = NOT borrow). */
static inline u32 alu_sub(u32 *cpsr, u32 a, u32 b, u32 cin)
{
    return alu_add(cpsr, a, ~b, cin);
}

static inline int arm_cond(u32 cpsr, u32 cond)
{
    int n = (cpsr & PSR_N) != 0, z = (cpsr & PSR_Z) != 0;
    int c = (cpsr & PSR_C) != 0, v = (cpsr & PSR_V) != 0;
    switch (cond & 15u) {
    case 0x0:
        return z;
    case 0x1:
        return !z;
    case 0x2:
        return c;
    case 0x3:
        return !c;
    case 0x4:
        return n;
    case 0x5:
        return !n;
    case 0x6:
        return v;
    case 0x7:
        return !v;
    case 0x8:
        return c && !z;
    case 0x9:
        return !c || z;
    case 0xA:
        return n == v;
    case 0xB:
        return n != v;
    case 0xC:
        return !z && n == v;
    case 0xD:
        return z || n != v;
    case 0xE:
        return 1;
    default:
        return 0; /* NV: never executes on ARMv4 */
    }
}

/* Number of 8-bit Booth steps the ARM9TDMI multiplier needs for Rs. */
static inline int alu_mul_steps(u32 rs, int is_signed)
{
    if (is_signed) {
        if ((rs & 0xFFFFFF00u) == 0 || (rs & 0xFFFFFF00u) == 0xFFFFFF00u) {
            return 1;
        }
        if ((rs & 0xFFFF0000u) == 0 || (rs & 0xFFFF0000u) == 0xFFFF0000u) {
            return 2;
        }
        if ((rs & 0xFF000000u) == 0 || (rs & 0xFF000000u) == 0xFF000000u) {
            return 3;
        }
        return 4;
    }
    if ((rs & 0xFFFFFF00u) == 0) {
        return 1;
    }
    if ((rs & 0xFFFF0000u) == 0) {
        return 2;
    }
    if ((rs & 0xFF000000u) == 0) {
        return 3;
    }
    return 4;
}

#endif
