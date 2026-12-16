/* ngage-emu: physical address bus (behind the ARM920T MMU).
 *
 * Every physical access goes through here. Regions are either backed by a
 * byte array (flash, SDRAM, internal SRAM) or by device callbacks (ASIC
 * peripherals). Each region carries its own access cost in CPU (FCLK)
 * cycles for nonsequential and sequential accesses.
 *
 * An access that hits no region is never silently satisfied: it is logged
 * with the PC and recorded as a bus fault so the machine can stop
 * ("strict" mode) or raise an external abort. That is how the real
 * N-Gage memory map is discovered from the ROM instead of guessed. */
#ifndef NG_BUS_H
#define NG_BUS_H

#include "ng_types.h"

#define NG_BUS_MAX_REGIONS 64

typedef u32  (*NgIoRead)(void *ctx, u32 offset, int size);
typedef void (*NgIoWrite)(void *ctx, u32 offset, u32 value, int size);

typedef struct NgRegion {
    const char *name;
    u32 base;
    u32 size;            /* bytes, power of two not required */
    u8 *mem;             /* backing store, or NULL for an I/O region */
    int writable;        /* for backed regions; writes to ROM are logged */
    int cost_n;          /* cycles for a nonsequential access */
    int cost_s;          /* cycles for a sequential access */
    NgIoRead  io_read;
    NgIoWrite io_write;
    void *io_ctx;
} NgRegion;

typedef struct NgBus {
    NgRegion region[NG_BUS_MAX_REGIONS];
    int count;
    /* Last fault, cleared by the reader. */
    int fault;
    u32 fault_addr;
    int fault_write;
    u32 last_addr;       /* for sequential-access detection */
    u32 *pc_for_log;     /* points at the CPU's current-instruction PC */
} NgBus;

void ng_bus_init(NgBus *bus);
NgRegion *ng_bus_map(NgBus *bus, const char *name, u32 base, u32 size,
                     u8 *mem, int writable, int cost_n, int cost_s);
NgRegion *ng_bus_map_io(NgBus *bus, const char *name, u32 base, u32 size,
                        NgIoRead rd, NgIoWrite wr, void *ctx,
                        int cost_n, int cost_s);

/* size is 1, 2 or 4; addr is aligned by the caller as the CPU requires.
 * *cycles is increased by the access cost. Returns 0 and sets bus->fault
 * on an unmapped access. */
u32  ng_bus_read(NgBus *bus, u32 addr, int size, int *cycles);
void ng_bus_write(NgBus *bus, u32 addr, u32 value, int size, int *cycles);

/* For device handlers: the guest touched a register inside a mapped device
 * whose behaviour is not modelled (yet). Logged with the PC and treated
 * like an unmapped access, so strict mode stops right there. */
void ng_bus_unhandled(NgBus *bus, const char *dev, u32 addr, int write, int size, u32 value);

/* Debugger access: no side effects, no cost, no fault logging. */
int  ng_bus_peek(NgBus *bus, u32 addr, int size, u32 *out);

#endif
