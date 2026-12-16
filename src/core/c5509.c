/* The audio DSP's peripherals (C5509 I/O space), see c5509.h.
 *
 * Modelled:
 * - registers of the EMIF, DMA, clock generator (CLKMD), timers, McBSPs,
 *   GPIO, I2C, external bus selection and idle control, with their reset
 *   values [SPRS205K 3.x]; bits the manual leaves undefined reset to 0
 *   [HYP];
 * - CLKMD [SPRU317K 3]: LOCK and BREAKLN are read only; enabling the PLL
 *   starts its phase-locking sequence, and LOCK reads 1 once it is done,
 *   after 100 us of the input clock (TI's rule of thumb, [HYP] for the
 *   real lock time); the CLKMD pin is taken to be low (reset 2002h, DIV1)
 *   [HYP];
 * - timers 0 and 1 [SPRU595C 1]: counted from the CPU clock (one cycle
 *   of the core, see c55x.c): PSC counts TDDR..0, then TIM counts down;
 *   one count after TIM is 0 TINT is raised (vectors 4 and 22, SPRS205K
 *   Table 3-40) and with ARB both reload; TLB loads them while set; TIM
 *   and PSC are read only;
 * - GPIO inputs read 0 [HYP].
 * - DMA channels synchronized to an event can be enabled; they wait;
 * - a McBSP receiver can leave reset: its clock comes from the sample rate
 *   generator (refused while it would run) or from the pin, which no device
 *   drives yet [HYP], so it waits.
 * Refused (strict): an unsynchronized DMA transfer, a timer started without
 * auto-reload (what it does at 0 is not documented), a timer clocked from
 * its pin, a McBSP transmitter or sample rate generator taken out of
 * reset, an I2C start or stop, the
 * watchdog enabled, and any access to the RTC, watchdog, MMC/SD, USB, ADC
 * and revision registers and the USB clock registers, which are not
 * modelled yet. */
#include "c5509.h"

#include <stdio.h>
#include <string.h>

typedef struct Reg
{
    u16 port;
    u8 periph;
    const char *name;
    u16 reset, undef;
} Reg;

static const Reg regs[] = {
#include "c5509_regs.h"
};

#define NREGS ((int)(sizeof regs / sizeof regs[0]))

#define CLKMD       0x1C00u
#define CLKMD_LOCK  (1u << 0)
#define CLKMD_BRKLN (1u << 1)
#define CLKMD_PLLEN (1u << 4)
#define LOCK_US     100u

static int find(u16 port)
{
    int lo = 0, hi = NREGS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (regs[mid].port == port) {
            return mid;
        }
        if (regs[mid].port < port) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

const char *c5509_name(u16 port)
{
    int i = find(port);
    return i < 0 ? NULL : regs[i].name;
}

void c5509_reset(NgC5509 *p)
{
    int i;
    memset(p, 0, sizeof *p);
    for (i = 0; i < NREGS; i++) {
        p->reg[regs[i].port] = regs[i].reset;
        p->periph[regs[i].port] = regs[i].periph;
    }
}

static u32 bypass_div(u16 clkmd)
{
    u32 d = (clkmd >> 2) & 3;
    return d == 0 ? 1 : d == 1 ? 2
                               : 4;
}

u32 c5509_cpu_hz(const NgC5509 *p)
{
    u16 m = p->reg[CLKMD];
    if (m & CLKMD_LOCK) {
        u32 mult = (m >> 7) & 0x1F, div = ((m >> 5) & 3) + 1;
        return (u32)((u64)C5509_CLKIN_HZ * mult / div);
    }
    return C5509_CLKIN_HZ / bypass_div(m);
}

static void clkmd_update(NgC5509 *p, u64 now)
{
    if (p->lock_at && now >= p->lock_at) {
        p->reg[CLKMD] |= CLKMD_LOCK;
        p->lock_at = 0;
    }
}

/* ---- timers ---- */

static const u16 timer_base[2] = { 0x1000, 0x2400 };
static const int timer_vec[2] = { 4, 22 };
#define TCR_TSS (1u << 4)
#define TCR_ARB (1u << 5)
#define TCR_TLB (1u << 10)

static int timer_running(const NgC5509 *p, int t)
{
    return !(p->reg[timer_base[t] + 2] & TCR_TSS);
}

/* Cycles until TINT from the current counts: PSC + 1 cycles to the first
 * TIM step, TDDR + 1 for each next one, TIM + 1 steps to TINT. */
static u64 timer_left(const NgC5509 *p, int t)
{
    u16 b = timer_base[t];
    u64 psc = (p->reg[b + 3] >> 6) & 15, tddr = p->reg[b + 3] & 15, tim = p->reg[b];
    return psc + 1 + tim * (tddr + 1);
}

static void timer_count(NgC5509 *p, int t, u64 now)
{
    u16 b = timer_base[t];
    u64 n = now - p->timer_at[t];
    p->timer_at[t] = now;
    if (!timer_running(p, t)) {
        return;
    }
    while (n) {
        u64 left = timer_left(p, t), tddr = p->reg[b + 3] & 15, psc = (p->reg[b + 3] >> 6) & 15;
        u64 tim = p->reg[b];
        if (n >= left) { /* TINT, then the reload (ARB is set while running) */
            n -= left;
            p->irq |= 1u << timer_vec[t];
            p->reg[b] = p->reg[b + 1];
            p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | ((p->reg[b + 3] & 15) << 6));
            if (n >= (tddr + 1) * ((u64)p->reg[b + 1] + 1)) {
                n %= (tddr + 1) * ((u64)p->reg[b + 1] + 1); /* more periods: one flag */
            }
            continue;
        }
        if (n <= psc) {
            psc -= n;
        } else {
            n -= psc + 1;
            tim -= 1 + n / (tddr + 1);
            psc = tddr - n % (tddr + 1);
        }
        p->reg[b] = (u16)tim;
        p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | (psc << 6));
        n = 0;
    }
}

static void timer_load(NgC5509 *p, int t)
{
    u16 b = timer_base[t];
    p->reg[b] = p->reg[b + 1];
    p->reg[b + 3] = (u16)((p->reg[b + 3] & 15) | ((p->reg[b + 3] & 15) << 6));
}

u64 c5509_sync(NgC5509 *p, u64 now)
{
    u64 next = ~(u64)0;
    int t;
    clkmd_update(p, now);
    for (t = 0; t < 2; t++) {
        timer_count(p, t, now);
        if (timer_running(p, t) && timer_left(p, t) < next) {
            next = timer_left(p, t);
        }
    }
    if (p->lock_at && p->lock_at - now < next) {
        next = p->lock_at - now;
    }
    return next;
}

u32 c5509_take_irqs(NgC5509 *p)
{
    u32 v = p->irq;
    p->irq = 0;
    return v;
}

/* A write to timer t's registers (offset 0-3). */
static int timer_write(NgC5509 *p, int t, int off, u16 v, char *why, int whylen);

static int refuse(char *why, int whylen, const char *what, u16 port)
{
    const char *n = c5509_name(port);
    snprintf(why, (size_t)whylen, "%s (port %04X, %s) not modelled", what, (unsigned)port,
             n ? n : "?");
    return C5509_UNMODELLED;
}

static int modelled(u8 periph)
{
    switch (periph) {
    case C5509_IDLE:
    case C5509_EMIF:
    case C5509_DMA:
    case C5509_CLKGEN:
    case C5509_TIMER:
    case C5509_MCBSP:
    case C5509_GPIO:
    case C5509_I2C:
    case C5509_EBSR:
        return 1;
    default:
        return 0;
    }
}

int c5509_read(NgC5509 *p, u16 port, u64 now, u16 *v, char *why, int whylen)
{
    u8 per = p->periph[port];
    if (per == C5509_NONE) {
        return C5509_NO_REGISTER;
    }
    if (!modelled(per) || (per == C5509_CLKGEN && port != CLKMD)) {
        *v = p->reg[port];
        return refuse(why, whylen, "read", port);
    }
    if (port == CLKMD) {
        clkmd_update(p, now);
    }
    if (per == C5509_TIMER) {
        timer_count(p, port >= 0x2400, now);
    }
    *v = p->reg[port];
    if (port == 0x3401) { /* IODATA: inputs read 0 [HYP] */
        *v &= p->reg[0x3400];
    }
    return C5509_OK;
}

int c5509_write(NgC5509 *p, u16 port, u16 v, u64 now, char *why, int whylen)
{
    u8 per = p->periph[port];
    if (per == C5509_NONE) {
        return C5509_NO_REGISTER;
    }
    if (!modelled(per) || (per == C5509_CLKGEN && port != CLKMD)) {
        p->reg[port] = v;
        return refuse(why, whylen, "write", port);
    }
    if (port == CLKMD) {
        /* bit 15 reads 0; LOCK and BREAKLN are read only */
        u16 keep = (u16)(p->reg[CLKMD] & (CLKMD_LOCK | CLKMD_BRKLN));
        v = (u16)((v & 0x7FFC) | keep);
        if (v & CLKMD_PLLEN) {
            /* (re)start the phase-locking sequence in bypass mode */
            v = (u16)(v & ~CLKMD_LOCK);
            p->lock_at = now + (u64)C5509_CLKIN_HZ / bypass_div(v) / 1000000u * LOCK_US;
            if (!p->lock_at) {
                p->lock_at = 1;
            }
        } else {
            v = (u16)(v & ~CLKMD_LOCK);
            p->lock_at = 0;
        }
        p->reg[CLKMD] = v;
        return C5509_OK;
    }
    if (per == C5509_TIMER) {
        int t = port >= 0x2400;
        timer_count(p, t, now);
        return timer_write(p, t, port & 3, v, why, whylen);
    }
    p->reg[port] = v;
    switch (per) {
    case C5509_DMA:
        /* DMA_CCRn (0x0C01 + 0x20n): EN, bit 7; SYNC, bits 4-0 [SPRU587]. A
         * channel synchronized to an event waits for it (none of the event
         * sources runs yet: starting one is refused); an unsynchronized
         * one would start at once. */
        if (port < 0x0E00 && (port & 0x1F) == 1 && (v & 0x80) && !(v & 0x1F)) {
            return refuse(why, whylen, "an unsynchronized DMA transfer", port);
        }
        break;
    case C5509_MCBSP:
        /* SPCR1: RRDY, RFULL (2, 1) read only, RRST bit 0; SPCR2: XEMPTY,
         * XRDY (2, 1) read only, XRST bit 0, GRST bit 6, FRST bit 7; PCR
         * (+12h): FSRM bit 10, CLKRM bit 8 [SPRU592E 12] */
        if ((port & 0xFF) == 5) {
            /* the receiver can leave reset: its clock is the pin or the
             * sample rate generator, which is refused, so it waits */
            p->reg[port] = (u16)(v & ~6u);
        } else if ((port & 0xFF) == 4) {
            p->reg[port] = (u16)(v & ~6u);
            if (v & 0xC1) {
                return refuse(why, whylen, "a McBSP transmitter or sample rate generator", port);
            }
        }
        break;
    case C5509_I2C:
        /* I2CMDR: STT bit 13, STP bit 11 [SPRU146] */
        if (port == 0x3C09 && (v & 0x2800)) {
            return refuse(why, whylen, "an I2C transfer", port);
        }
        break;
    default:
        break;
    }
    return C5509_OK;
}

static int timer_write(NgC5509 *p, int t, int off, u16 v, char *why, int whylen)
{
    u16 b = timer_base[t];
    switch (off) {
    case 0: /* TIM: read only */
        return C5509_OK;
    case 1:
        p->reg[b + 1] = v;
        break;
    case 2:
        /* INTEXT and ERRTIM (14, 13) and bit 0 are read only */
        p->reg[b + 2] = (u16)((v & 0x9FFE) | (p->reg[b + 2] & 0x6001));
        break;
    default: /* PRSC: TDDR only */
        p->reg[b + 3] = (u16)((p->reg[b + 3] & 0x03C0) | (v & 15));
        break;
    }
    if (p->reg[b + 2] & TCR_TLB) {
        timer_load(p, t);
    }
    if (timer_running(p, t)) {
        if (!(p->reg[b + 2] & TCR_ARB)) {
            return refuse(why, whylen, "a timer without auto-reload", (u16)(b + 2));
        }
        if (((p->reg[b + 2] >> 11) & 3) == 3) {
            return refuse(why, whylen, "a timer clocked from its pin", (u16)(b + 2));
        }
    }
    return C5509_OK;
}
