/* ngage-emu: the Bluetooth module's processor, see btcpu.h.
 *
 * Memory map, from the firmware's start-up code [IMG]:
 *   0x00000000  flash. The firmware is linked at 0x8010: its exception
 *               handlers' addresses (0x81A8-0x81C0 set r4 to 1-4 for
 *               undefined instruction, SWI, prefetch and data abort) and
 *               its table of 7 task stacks at 0x35024 only fit there. The
 *               first 32 KB are not in Nokia's files: [HYP] the module's
 *               boot block, which starts the firmware and passes it the
 *               exception vectors; 0x8000-0x800F [HYP] a header. The boot
 *               block's stand-in here: at 0x00 + 4n a branch to the
 *               firmware's vector at 0x8010 + 4n.
 *   0x00040000  RAM, 32 KB: the start-up code copies its data to
 *               0x40040-0x408C8, clears 0x408C8-0x46FA0, fills the stacks
 *               (0x46F50-0x46FA0) with AAAAAAAA and stops if the data would
 *               pass 0x48000. It copies its vector table (0x38 bytes of
 *               ldr pc, ... and their addresses, from 0x8030) to 0x40000,
 *               where its own exception vectors branch (vector n to
 *               0x40000 + 4 (n - 1)).
 *   0x00060000  registers, 16-bit. The start-up code writes 0x11 to
 *               0x60700, 3 to 0x607DC, 0 to 0x607D6, 0x607D4 and 0x60704.
 *
 * Registers are kept as storage and logged until their meaning is known:
 * a read gives what was last written [HYP]. */
#include "btcpu.h"

#include "log.h"

#include <string.h>

/* [HYP] 0x60240: the Bluetooth clock. Writing bit 0 of +0 starts it. +2
 * counts microseconds down from +12h (311: 312 us, a Bluetooth clock tick
 * of 312.5 us) and reloads; each reload steps the native clock, the 28
 * bits at +14h (low) and +16h (high). +18h/+1Ah read the native clock
 * plus +20h/+22h [HYP: the piconet clock and its offset]. The firmware
 * reads each pair until two reads agree, and its start-up waits for an
 * odd tick with the count under 100. */
static void clk_update(NgBtCpu *b)
{
    u16 *r = b->io + 0x240 / 2;
    if (r[0] & 1u) {
        u32 period = r[0x12 / 2] + 1u;
        u64 us = (b->cpu.cycles - b->clk_start) * 1000000u / NG_BTCPU_HZ;
        u32 clkn = (b->clk_base + (u32)(us / period)) & 0x0FFFFFFFu;
        u32 clk = (clkn + ((u32)r[0x22 / 2] << 16 | r[0x20 / 2])) & 0x0FFFFFFFu;
        r[0x02 / 2] = (u16)(r[0x12 / 2] - (u32)(us % period));
        r[0x14 / 2] = (u16)clkn;
        r[0x16 / 2] = (u16)(clkn >> 16);
        r[0x18 / 2] = (u16)clk;
        r[0x1A / 2] = (u16)(clk >> 16);
    }
}

static u32 io_read(void *ctx, u32 off, int size)
{
    NgBtCpu *b = (NgBtCpu *)ctx;
    u32 i = (off & (NG_BTCPU_IO_SIZE - 1u)) >> 1;
    u32 v;
    if (off >= 0x240u && off < 0x260u) {
        clk_update(b);
    }
    v = b->io[i];
    if (size == 4 && i + 1u < NG_BTCPU_IO_SIZE / 2) {
        v |= (u32)b->io[i + 1] << 16;
    } else if (size == 1) {
        v = (off & 1u) ? v >> 8 : v & 0xFFu;
    }
    b->io_reads[i]++;
    if (b->log_io) {
        ng_log(NG_LOG_INFO, "btcpu: pc %08X read  %05X (%d) = %X", b->cpu.pc, NG_BTCPU_IO_BASE + off, size, v);
    }
    return v;
}

static void io_write(void *ctx, u32 off, u32 v, int size)
{
    NgBtCpu *b = (NgBtCpu *)ctx;
    u32 i = (off & (NG_BTCPU_IO_SIZE - 1u)) >> 1;
    if (size == 1) {
        b->io[i] = (u16)((off & 1u) ? (b->io[i] & 0x00FFu) | (v & 0xFFu) << 8 : (b->io[i] & 0xFF00u) | (v & 0xFFu));
    } else {
        b->io[i] = (u16)v;
        if (size == 4 && i + 1u < NG_BTCPU_IO_SIZE / 2) {
            b->io[i + 1] = (u16)(v >> 16);
        }
    }
    b->io_writes[i]++;
    /* [HYP] the serial link at 0x608C0 (the radio's?): writing +16h
     * starts a transfer, bit 0 there is busy; it finishes at once */
    if (off == 0x8D6u) {
        b->io[i] &= (u16)~1u;
    }
    if (off == 0x240u && (v & 1u)) {
        b->clk_base = (u32)b->io[0x256 / 2] << 16 | b->io[0x254 / 2];
        b->clk_start = b->cpu.cycles;
    }
    if (b->log_io) {
        ng_log(NG_LOG_INFO, "btcpu: pc %08X write %05X (%d) = %X", b->cpu.pc, NG_BTCPU_IO_BASE + off, size, v);
    }
}

/* --- the module's flash: ST M28R400CB ---------------------------------
 *
 * 4 Mbit, 16-bit, bottom boot blocks; ST's command set (the firmware's
 * dev_flash.c tells the part by it): FFh read array, 90h read electronic
 * signature (manufacturer 0020h, device 882Bh: the code the firmware takes
 * for its ST part [IMG]), 98h CFI query, 70h read status, 50h clear status, 40h or
 * 10h then the word to program, 20h then D0h to erase the block. The
 * firmware asks with 98h and reads the signature words at 0 and 2, so in
 * query mode those read as the signature [IMG]. The firmware's other
 * probe, AMD's unlock cycles (AAAAh/5554h) and 90h, reads the same here.
 * Program and erase finish at once [HYP]; status 80h is ready. Blocks:
 * [HYP] eight of 8 KB at the bottom, then 64 KB, as ST's bottom-boot
 * parts of the time. */
#define FL_READ   0
#define FL_ID     1
#define FL_STATUS 2
#define FL_PROG   3
#define FL_ERASE  4

static u32 fl_block_size(u32 off)
{
    return off < 0x10000u ? 0x2000u : 0x10000u;
}

static const u8 *flash_direct(void *ctx, u32 off, u32 *avail)
{
    NgBtCpu *b = (NgBtCpu *)ctx;
    if (b->fl_mode != FL_READ) {
        return NULL;
    }
    *avail = NG_BTCPU_FLASH_SIZE - off;
    return b->flash + off;
}

static u32 flash_read(void *ctx, u32 off, int size)
{
    NgBtCpu *b = (NgBtCpu *)ctx;
    u32 v;
    switch (b->fl_mode) {
    case FL_ID:
        v = (off & ~1u) == 0 ? 0x0020u : (off & ~1u) == 2 ? 0x882Bu
                                                          : 0u;
        break;
    case FL_STATUS:
    case FL_PROG:
    case FL_ERASE:
        v = b->fl_status;
        break;
    default:
        v = b->flash[off] | (u32)b->flash[off + 1] << 8;
        if (size == 4) {
            v |= (u32)(b->flash[off + 2] | b->flash[off + 3] << 8) << 16;
        }
        return size == 1 ? v & 0xFFu : v;
    }
    return size == 1 ? ((off & 1u) ? v >> 8 : v & 0xFFu) : v;
}

static void flash_mode(NgBtCpu *b, int mode)
{
    if (b->fl_mode != mode) {
        b->fl_mode = mode;
        ng_bus_changed(&b->bus);
    }
}

static void flash_write(void *ctx, u32 off, u32 v, int size)
{
    NgBtCpu *b = (NgBtCpu *)ctx;
    u16 w = (u16)v;
    (void)size;
    if (b->fl_cmd == 0x40u || b->fl_cmd == 0x10u) {
        b->flash[off & ~1u] &= (u8)w;
        b->flash[(off & ~1u) + 1] &= (u8)(w >> 8);
        b->fl_cmd = 0;
        b->fl_status = 0x80u;
        flash_mode(b, FL_STATUS);
        return;
    }
    if (b->fl_cmd == 0x20u) {
        b->fl_cmd = 0;
        if ((w & 0xFFu) == 0xD0u) {
            u32 bs = fl_block_size(off);
            memset(b->flash + (off & ~(bs - 1u)), 0xFF, bs);
            b->fl_status = 0x80u;
        } else {
            b->fl_status = 0xB0u; /* command sequence error */
        }
        flash_mode(b, FL_STATUS);
        return;
    }
    switch (w & 0xFFu) {
    case 0xFF:
    case 0xF0: /* AMD's reset, from the firmware's other probe */
        flash_mode(b, FL_READ);
        break;
    case 0x90:
    case 0x98:
        flash_mode(b, FL_ID);
        break;
    case 0x70:
        flash_mode(b, FL_STATUS);
        break;
    case 0x50:
        b->fl_status = 0x80u;
        break;
    case 0x40:
    case 0x10:
    case 0x20:
        b->fl_cmd = (u8)w;
        flash_mode(b, FL_STATUS);
        break;
    default:
        /* AMD's unlock cycles (AAh, 55h) and anything unknown */
        if (b->log_io) {
            ng_log(NG_LOG_INFO, "btcpu: flash write %05X = %04X", off, w);
        }
        break;
    }
}

void ng_btcpu_reset(NgBtCpu *b)
{
    memset(b->ram, 0, sizeof b->ram);
    memset(b->io, 0, sizeof b->io);
    b->fl_mode = FL_READ;
    b->fl_cmd = 0;
    b->fl_status = 0x80u;
    arm_reset(&b->cpu);
    arm_set_clock(&b->cpu, NG_BTCPU_HZ);
    arm_write_pc(&b->cpu, 0);
}

int ng_btcpu_init(NgBtCpu *b, const u8 *fw, u32 size)
{
    u32 n;
    if (size > NG_BTCPU_FLASH_SIZE - NG_BTCPU_APP_BASE) {
        return 0;
    }
    memset(b, 0, sizeof *b);
    memset(b->flash, 0xFF, sizeof b->flash);
    memcpy(b->flash + NG_BTCPU_APP_BASE, fw, size);
    /* the boot block's stand-in: B 0x8010 + 4n at 4n [HYP] */
    for (n = 0; n < 8; n++) {
        u32 insn = 0xEA000000u | (((NG_BTCPU_APP_BASE - 8u) >> 2) & 0x00FFFFFFu);
        b->flash[4 * n] = (u8)insn;
        b->flash[4 * n + 1] = (u8)(insn >> 8);
        b->flash[4 * n + 2] = (u8)(insn >> 16);
        b->flash[4 * n + 3] = (u8)(insn >> 24);
    }
    ng_bus_init(&b->bus);
    /* [HYP] the flash is seen up to the RAM; all timings are guesses */
    {
        NgRegion *r = ng_bus_map_io(&b->bus, "bt flash", 0, NG_BTCPU_RAM_BASE, flash_read, flash_write, b, 2, 2);
        r->io_direct = flash_direct;
    }
    ng_bus_map(&b->bus, "bt ram", NG_BTCPU_RAM_BASE, NG_BTCPU_RAM_SIZE, b->ram, 1, 1, 1);
    ng_bus_map_io(&b->bus, "bt registers", NG_BTCPU_IO_BASE, NG_BTCPU_IO_SIZE, io_read, io_write, b, 2, 2);
    arm_init(&b->cpu, &b->bus);
    b->cpu.strict = 1;
    b->cpu.idle_pc = 0;
    ng_btcpu_reset(b);
    return 1;
}

static void put16(u8 *p, u16 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

void ng_btcpu_format_eeprom(NgBtCpu *b)
{
    u8 *a = b->flash + NG_BTCPU_EE_BASE;
    u8 *s = a + NG_BTCPU_EE_SIZE;
    memset(a, 0xFF, 2 * NG_BTCPU_EE_SIZE);
    /* the block in use: marker, state FFF8h, 0001h, erase count 1, and
     * 0001h at +18h, as the start-up code looks for them */
    put16(a, 0xF0F0u);
    put16(a + 2, 0xFFF8u);
    put16(a + 4, 0x0001u);
    put16(a + 0xC, 1);
    put16(a + 0xE, 0);
    put16(a + 0x18, 0x0001u);
    /* the spare: formatted, state FFFEh */
    put16(s, 0xF0F0u);
    put16(s + 2, 0xFFFEu);
    put16(s + 0xC, 1);
    put16(s + 0xE, 0);
}

ArmStop ng_btcpu_run(NgBtCpu *b, u64 cycles)
{
    return arm_run(&b->cpu, cycles);
}
