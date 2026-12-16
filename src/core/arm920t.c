/* ngage-emu: ARM920T core: state, modes, exceptions, memory path, run loop. */
#include "arm920t.h"
#include "log.h"
#include "timing.h"

#include <string.h>

static int bank_of(u32 mode)
{
    switch (mode & 0x1Fu) {
    case ARM_MODE_USR:
    case ARM_MODE_SYS:
        return 0;
    case ARM_MODE_FIQ:
        return 1;
    case ARM_MODE_IRQ:
        return 2;
    case ARM_MODE_SVC:
        return 3;
    case ARM_MODE_ABT:
        return 4;
    case ARM_MODE_UND:
        return 5;
    default:
        return -1;
    }
}

int arm_mode_has_spsr(u32 cpsr)
{
    return bank_of(cpsr) > 0;
}

void arm_switch_mode(ArmCpu *c, u32 mode)
{
    int ob = bank_of(c->cpsr), nb = bank_of(mode);
    int i;
    if (nb < 0) {
        /* Reserved mode encodings are UNPREDICTABLE. Record and keep the
         * register bank of the old mode. */
        ng_log(NG_LOG_WARN, "cpu: switch to reserved mode %02X at %08X", mode & 0x1F, c->pc);
        nb = ob < 0 ? 0 : ob;
    }
    if (ob < 0) {
        ob = 0;
    }
    if (ob != nb) {
        if (ob == 1) {
            for (i = 0; i < 5; i++) {
                c->fiq_r8_12[i] = c->r[8 + i];
                c->r[8 + i] = c->usr_r8_12[i];
            }
        }
        c->bank_r13[ob] = c->r[13];
        c->bank_r14[ob] = c->r[14];
        c->bank_spsr[ob] = c->spsr;
        if (nb == 1) {
            for (i = 0; i < 5; i++) {
                c->usr_r8_12[i] = c->r[8 + i];
                c->r[8 + i] = c->fiq_r8_12[i];
            }
        }
        c->r[13] = c->bank_r13[nb];
        c->r[14] = c->bank_r14[nb];
        c->spsr = c->bank_spsr[nb];
    }
    c->cpsr = (c->cpsr & ~0x1Fu) | (mode & 0x1Fu);
}

void arm_set_cpsr(ArmCpu *c, u32 value)
{
    arm_switch_mode(c, value & 0x1Fu);
    c->cpsr = value;
}

u32 arm_get_user_reg(ArmCpu *c, int n)
{
    int b = bank_of(c->cpsr);
    if (n >= 8 && n <= 12 && b == 1) {
        return c->usr_r8_12[n - 8];
    }
    if ((n == 13 || n == 14) && b > 0) {
        return n == 13 ? c->bank_r13[0] : c->bank_r14[0];
    }
    return c->r[n];
}

void arm_set_user_reg(ArmCpu *c, int n, u32 v)
{
    int b = bank_of(c->cpsr);
    if (n >= 8 && n <= 12 && b == 1) {
        c->usr_r8_12[n - 8] = v;
        return;
    }
    if ((n == 13 || n == 14) && b > 0) {
        if (n == 13) {
            c->bank_r13[0] = v;
        } else {
            c->bank_r14[0] = v;
        }
        return;
    }
    c->r[n] = v;
}

void arm_write_pc(ArmCpu *c, u32 addr)
{
    c->next_pc = addr;
    c->branched = 1;
}

/* ---- interlocks ---- */

void arm_use_reg(ArmCpu *c, int reg)
{
    u64 now = c->cycles + (u64)c->insn_cycles;
    if (c->reg_ready[reg] > now) {
        c->insn_cycles += (int)(c->reg_ready[reg] - now);
    }
}

void arm_loaded_reg(ArmCpu *c, int reg, int latency)
{
    c->reg_ready[reg] = c->cycles + (u64)c->insn_cycles + (u64)latency;
}

/* ---- exceptions ---- */

static void enter_exception(ArmCpu *c, u32 vector, u32 mode, u32 lr, int mask_fiq)
{
    u32 old = c->cpsr;
    arm_switch_mode(c, mode);
    c->spsr = old;
    c->r[14] = lr;
    c->cpsr = (c->cpsr & ~(PSR_T | 0x1Fu)) | mode | PSR_I | (mask_fiq ? PSR_F : 0u);
    arm_write_pc(c, ((c->cp15.control & CR_V) ? 0xFFFF0000u : 0u) + vector);
    c->insn_cycles += T_EXCEPTION;
}

void arm_exc_undefined(ArmCpu *c)
{
    u32 lr = c->pc + ((c->cpsr & PSR_T) ? 2u : 4u);
    enter_exception(c, 0x04, ARM_MODE_UND, lr, 0);
}

void arm_exc_swi(ArmCpu *c)
{
    u32 lr = c->pc + ((c->cpsr & PSR_T) ? 2u : 4u);
    enter_exception(c, 0x08, ARM_MODE_SVC, lr, 0);
}

static void exc_prefetch_abort(ArmCpu *c)
{
    enter_exception(c, 0x0C, ARM_MODE_ABT, c->pc + 4u, 0);
}

void arm_exc_data_abort(ArmCpu *c)
{
    if (c->stop == ARM_STOP_BUS_FAULT) {
        /* Strict mode: the instruction is abandoned and will re-execute
         * when the machine resumes. No architectural state changed. */
        c->next_pc = c->pc;
        c->branched = 1;
        return;
    }
    enter_exception(c, 0x10, ARM_MODE_ABT, c->pc + 8u, 0);
}

/* ---- memory path ---- */

static void data_fault(ArmCpu *c, u32 va, u32 fsr)
{
    if (c->abort) {
        return; /* only the first fault is recorded */
    }
    c->abort = 1;
    c->cp15.dfsr = fsr;
    c->cp15.far = cp15_mva(c, va);
}

static int bus_check(ArmCpu *c)
{
    if (!c->bus->fault) {
        return 1;
    }
    c->bus->fault = 0;
    if (c->strict) {
        c->stop = ARM_STOP_BUS_FAULT;
        c->abort = 1;
        return 0;
    }
    return 0;
}

u32 arm_read(ArmCpu *c, u32 va, int size, int user)
{
    u32 pa, fsr, v;
    u8 cb = 0;
    int cyc = 0, cached;
    if ((c->cp15.control & CR_A) && (va & (u32)(size - 1))) {
        data_fault(c, va, 0x1);
        return 0;
    }
    fsr = cp15_translate(c, va, 0, user, &pa, &cb);
    if (fsr) {
        data_fault(c, va, fsr);
        return 0;
    }
    /* Until the cache model lands, a cacheable access in an enabled
     * D-cache is treated as a hit (no memory cycles). See ACCURACY.md. */
    cached = (c->cp15.control & CR_C) && (c->cp15.control & CR_M) && (cb & 2);
    v = ng_bus_read(c->bus, pa & ~(u32)(size - 1), size, cached ? NULL : &cyc);
    if (!bus_check(c)) {
        if (c->stop != ARM_STOP_BUS_FAULT) {
            data_fault(c, va, 0x8);
        }
        return 0;
    }
    c->insn_cycles += cyc;
    return v;
}

void arm_write(ArmCpu *c, u32 va, u32 value, int size, int user)
{
    u32 pa, fsr;
    u8 cb = 0;
    int cyc = 0;
    if ((c->cp15.control & CR_A) && (va & (u32)(size - 1))) {
        data_fault(c, va, 0x1);
        return;
    }
    fsr = cp15_translate(c, va, 1, user, &pa, &cb);
    if (fsr) {
        data_fault(c, va, fsr);
        return;
    }
    /* Bufferable writes go to the write buffer and cost nothing at issue
     * until the write-buffer model lands. */
    ng_bus_write(c->bus, pa & ~(u32)(size - 1), value, size,
                 ((c->cp15.control & CR_M) && (cb & 1)) ? NULL : &cyc);
    if (!bus_check(c)) {
        if (c->stop != ARM_STOP_BUS_FAULT) {
            data_fault(c, va, 0x8);
        }
        return;
    }
    c->insn_cycles += cyc;
}

/* Returns 0 on a prefetch abort (IFSR set). */
static int fetch(ArmCpu *c, u32 va, int size, u32 *out)
{
    u32 pa, fsr;
    u8 cb = 0;
    int cyc = 0, cached;
    fsr = cp15_translate(c, va, 2, (c->cpsr & 0x1Fu) == ARM_MODE_USR, &pa, &cb);
    if (fsr) {
        c->cp15.ifsr = fsr;
        return 0;
    }
    /* With the MMU off every fetch is cacheable when the I-cache is on. */
    cached = (c->cp15.control & CR_I) && (!(c->cp15.control & CR_M) || (cb & 2));
    *out = ng_bus_read(c->bus, pa, size, cached ? NULL : &cyc);
    if (c->bus->fault) {
        c->bus->fault = 0;
        if (c->strict) {
            c->stop = ARM_STOP_BUS_FAULT;
            return -1;
        }
        c->cp15.ifsr = 0x8;
        return 0;
    }
    c->insn_cycles += cyc;
    return 1;
}

/* ---- lifecycle ---- */

void arm_init(ArmCpu *c, NgBus *bus)
{
    memset(c, 0, sizeof *c);
    c->bus = bus;
    c->strict = 1;
    bus->pc_for_log = &c->pc;
    arm_reset(c);
}

void arm_reset(ArmCpu *c)
{
    NgBus *bus = c->bus;
    int strict = c->strict, trace = c->trace;
    u64 trace_from = c->trace_from;
    u64 cycles = c->cycles;
    int (*rom_hle)(struct ArmCpu *, void *, u32) = c->rom_hle;
    void *rom_hle_ctx = c->rom_hle_ctx;
    u32 fw_hook_pc = c->fw_hook_pc;
    int (*fw_hook)(struct ArmCpu *, void *) = c->fw_hook;
    void *fw_hook_ctx = c->fw_hook_ctx;
    memset(c, 0, sizeof *c);
    c->bus = bus;
    c->strict = strict;
    c->trace = trace;
    c->trace_from = trace_from;
    c->cycles = cycles;
    c->rom_hle = rom_hle;
    c->rom_hle_ctx = rom_hle_ctx;
    c->fw_hook_pc = fw_hook_pc;
    c->fw_hook = fw_hook;
    c->fw_hook_ctx = fw_hook_ctx;
    c->lfsr = 0xACE1u;
    /* Registers other than CPSR are UNPREDICTABLE after reset; zero them
     * so runs are deterministic. CPSR: SVC, IRQ and FIQ masked, ARM. */
    c->cpsr = ARM_MODE_SVC | PSR_I | PSR_F;
    cp15_reset(c);
    c->next_pc = (c->cp15.control & CR_V) ? 0xFFFF0000u : 0u;
}

void arm_set_irq(ArmCpu *c, int level) { c->irq_line = level; }
void arm_set_fiq(ArmCpu *c, int level) { c->fiq_line = level; }

ArmStop arm_run(ArmCpu *c, u64 budget)
{
    u64 end = c->cycles + budget;
    c->stop = ARM_STOP_NONE;
    while (c->cycles < end) {
        u32 insn = 0;
        int f;

        if (c->wfi) {
            /* nIRQ/nFIQ wake the core regardless of the CPSR masks. */
            if (c->irq_line || c->fiq_line) {
                c->wfi = 0;
            } else {
                c->cycles = end;
                break;
            }
        }

        c->pc = c->next_pc;
        c->insn_cycles = 0;
        c->branched = 0;
        c->abort = 0;

        if (c->fiq_line && !(c->cpsr & PSR_F)) {
            c->pc = c->next_pc;
            enter_exception(c, 0x1C, ARM_MODE_FIQ, c->next_pc + 4u, 1);
            c->cycles += (u64)c->insn_cycles;
            continue;
        }
        if (c->irq_line && !(c->cpsr & PSR_I)) {
            enter_exception(c, 0x18, ARM_MODE_IRQ, c->next_pc + 4u, 0);
            c->cycles += (u64)c->insn_cycles;
            continue;
        }

        if (c->fw_hook && c->pc == c->fw_hook_pc && c->fw_hook(c, c->fw_hook_ctx)) {
            c->cycles += 1u;
            continue;
        }

        /* On-chip ROM: emulate the routine instead of fetching (asic.c). */
        if (c->rom_hle && (c->pc & ~0xFFFu) == 0x58000000u) {
            u32 off = c->pc & 0xFFFu;
            if (off >= 0xCF4u && off <= 0xF38u &&
                c->rom_hle(c, c->rom_hle_ctx, off)) {
                c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
                if (c->stop) {
                    break;
                }
                continue;
            }
        }

        if (c->cpsr & PSR_T) {
            f = fetch(c, c->pc, 2, &insn);
            c->next_pc = c->pc + 2u;
            c->r[15] = c->pc + 4u;
        } else {
            f = fetch(c, c->pc, 4, &insn);
            c->next_pc = c->pc + 4u;
            c->r[15] = c->pc + 8u;
        }
        if (f < 0) {
            c->next_pc = c->pc;
            break;
        }
        if (f == 0) {
            exc_prefetch_abort(c);
        } else {
            if (c->trace && c->cycles >= c->trace_from) {
                ng_log(NG_LOG_TRACE, "%08X: %0*X  cpsr=%08X", c->pc,
                       (c->cpsr & PSR_T) ? 4 : 8, insn, c->cpsr);
            }
            if (c->cpsr & PSR_T) {
                arm_exec_thumb(c, insn);
            } else {
                arm_exec_arm(c, insn);
            }
        }
        c->cycles += (u64)(c->insn_cycles > 0 ? c->insn_cycles : 1);
        if (c->stop) {
            break;
        }
    }
    if (!c->stop && c->cycles >= end) {
        c->stop = ARM_STOP_BUDGET;
    }
    return c->stop;
}

void arm_dump(const ArmCpu *c)
{
    int i;
    for (i = 0; i < 16; i += 4) {
        ng_log(NG_LOG_INFO, "r%-2d=%08X r%-2d=%08X r%-2d=%08X r%-2d=%08X",
               i, c->r[i], i + 1, c->r[i + 1], i + 2, c->r[i + 2], i + 3, c->r[i + 3]);
    }
    ng_log(NG_LOG_INFO, "pc=%08X cpsr=%08X spsr=%08X cycles=%llu",
           c->pc, c->cpsr, c->spsr, (unsigned long long)c->cycles);
    ng_log(NG_LOG_INFO, "cp15: ctrl=%08X ttb=%08X dacr=%08X dfsr=%08X ifsr=%08X far=%08X pid=%08X",
           c->cp15.control, c->cp15.ttb, c->cp15.dacr, c->cp15.dfsr,
           c->cp15.ifsr, c->cp15.far, c->cp15.fcse_pid);
}
