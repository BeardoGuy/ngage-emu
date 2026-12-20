/* ngbenchk.dll: kernel side of ngbench.
 *
 * ngbench.ldd is a stub driver (written by ngpeek's cmake/make_ldd.py)
 * that imports this DLL. When the program loads the driver, the EKA1
 * kernel calls the stub's factory function in supervisor mode, in the file
 * server's (the loader's) context, which passes the request patched into
 * the stub to ngbench_kernel().
 *
 * The request points at a job table in a global chunk the program made.
 * For every job the driver turns interrupts off, opens every domain (the
 * file server cannot reach the program's chunk through its own), reads
 * timer 0's counter, calls the job's generated code, reads the counter
 * again and puts everything back. Timer 0 counts down at 26 MHz and
 * reloads every 1/64 s, so a job must take less than 15 ms.
 *
 * Nothing is written to hardware: the driver only reads the timer, the
 * MCU DPLL and CP15 control, and writes the chunk and the domain register. */
#include "ngbench_shared.h"

typedef unsigned int u32;

static u32 read_cpsr(void)
{
    u32 v;
    __asm__ volatile("mrs %0, cpsr" : "=r"(v));
    return v;
}

static void write_cpsr_c(u32 v) { __asm__ volatile("msr cpsr_c, %0" : : "r"(v)); }

static u32 read_dacr(void)
{
    u32 v;
    __asm__ volatile("mrc p15, 0, %0, c3, c0, 0" : "=r"(v));
    return v;
}

static void write_dacr(u32 v) { __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" : : "r"(v)); }

static u32 read_control(void)
{
    u32 v;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    return v;
}

typedef void (*TestFn)(volatile NgBenchCtx *ctx);

/* Export 1, called by ngbench.ldd's factory function in supervisor mode.
 * Returns NULL, so the driver load ends with KErrNoMemory. */
void *ngbench_kernel(const volatile NgBenchRequest *req)
{
    volatile NgBenchHeader *h;
    volatile NgBenchJob *jobs;
    u32 i, cpsr, dacr;

    if (req->magic != NGBENCH_SLOT_MAGIC) {
        return 0;
    }
    h = (volatile NgBenchHeader *)req->header;
    jobs = (volatile NgBenchJob *)(req->header + NGBENCH_JOBS);
    cpsr = read_cpsr();
    dacr = read_dacr();

    write_cpsr_c(cpsr | 0xC0);
    write_dacr(0xFFFFFFFFu);
    if (h->magic == NGBENCH_MAGIC) {
        h->reload = *(volatile const u32 *)NGBENCH_TIMER0_RELOAD;
        h->dpll = *(volatile const unsigned short *)NGBENCH_MCU_DPLL;
        h->control = read_control();
        h->cpsr = cpsr;
    }
    write_dacr(dacr);
    write_cpsr_c(cpsr);

    for (i = req->first; i < req->first + req->count && i < NGBENCH_MAX_JOBS; i++) {
        volatile NgBenchJob *j = &jobs[i];
        u32 t0, t1;
        write_cpsr_c(cpsr | 0xC0);
        write_dacr(0xFFFFFFFFu);
        if (h->magic == NGBENCH_MAGIC && j->code) {
            TestFn fn = (TestFn)j->code;
            volatile NgBenchCtx *ctx = (volatile NgBenchCtx *)j->ctx;
            ctx->iters = j->iters;
            t0 = *(volatile const u32 *)NGBENCH_TIMER0_COUNT;
            fn(ctx);
            t1 = *(volatile const u32 *)NGBENCH_TIMER0_COUNT;
            j->t0 = t0;
            j->t1 = t1;
            h->done = i + 1;
        }
        write_dacr(dacr);
        write_cpsr_c(cpsr);
    }
    return 0;
}
