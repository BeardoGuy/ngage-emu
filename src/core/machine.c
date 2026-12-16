/* ngage-emu: N-Gage physical memory map and device wiring.
 *
 * The N-Gage's Nokia ASIC is undocumented, so this map is built from the
 * ROM itself: anything the bootstrap touches that is not mapped below
 * stops the machine (strict mode) with the address and PC, and is then
 * identified and added here. Every entry records its provenance:
 *   [ROM]   derived from the ROM image or its bootstrap code
 *   [HYP]   working hypothesis, to be confirmed by tracing / hardware
 */
#include "machine.h"
#include "log.h"

#include <stdlib.h>
#include <string.h>

/* [ROM] Flash: three 8 MB AMD chips at physical 0x00000000, 0x02000000
 * and 0x04000000, the addresses Nokia's firmware files write to (see
 * nokiafw.h); the bootstrap also probes 0x06000000, which has no chip.
 * The Symbian ROM image (linked at 0x50000000) is spread over them: its
 * first 7 MB in the chip at 0, the next 4 MB at 0x02000000 and the rest at
 * 0x04000000; the MMU joins them. The language pack fills the top of the
 * chip at 0x04000000. Wait states are placeholders [CAL]. */
#define FLASH_COST_N   4
#define FLASH_COST_S   2

/* [ROM] RAM: kind-2 region at 0x0A000000, 16 MB, the size of the NEM-4's
 * 128 Mbit SDRAM. The bootstrap probes it with test patterns. */
#define SDRAM_PA       0x0A000000u
#define SDRAM_SIZE     0x01000000u
#define SDRAM_COST_N   4
#define SDRAM_COST_S   1

int ng_machine_init(NgMachine *m, const u8 *flash)
{
    static const char *names[NG_FLASH_CHIPS] = { "flash0", "flash1", "flash2" };
    char err[160];
    int i;
    memset(m, 0, sizeof *m);
    memcpy(m->imei, NG_IMEI_DEFAULT, sizeof m->imei);
    memcpy(m->mmc_cid, ng_cid_default, sizeof m->mmc_cid);
    if (!ng_rom_parse_header(flash, NG_FLASH_CHIP_SIZE, &m->rom_info, err, sizeof err)) {
        ng_log(NG_LOG_ERROR, "flash: %s", err);
        return 0;
    }
    m->rom = (u8 *)malloc(NG_FLASH_IMAGE_SIZE);
    if (!m->rom) return 0;
    memcpy(m->rom, flash, NG_FLASH_IMAGE_SIZE);

    ng_bus_init(&m->bus);
    m->sdram = (u8 *)calloc(1, SDRAM_SIZE);
    if (!m->sdram) { free(m->rom); return 0; }
    for (i = 0; i < NG_FLASH_CHIPS; i++)
        ng_flash_map(&m->flash[i], &m->bus, names[i], (u32)i * NG_FLASH_CHIP_STRIDE,
                     m->rom + (size_t)i * NG_FLASH_CHIP_SIZE, NG_FLASH_CHIP_SIZE,
                     FLASH_COST_N, FLASH_COST_S);
    ng_bus_map(&m->bus, "sdram", SDRAM_PA, SDRAM_SIZE, m->sdram, 1, SDRAM_COST_N, SDRAM_COST_S);

    arm_init(&m->cpu, &m->bus);
    ng_asic_init(&m->asic, &m->bus, &m->cpu);
    ng_machine_reset(m);
    return 1;
}

void ng_machine_free(NgMachine *m)
{
    int i;
    for (i = 0; i < NG_FLASH_CHIPS; i++) ng_flash_free(&m->flash[i]);
    free(m->rom);
    free(m->sdram);
    m->rom = NULL;
    m->sdram = NULL;
}

void ng_machine_reset(NgMachine *m)
{
    int i;
    arm_reset(&m->cpu);
    ng_asic_reset(&m->asic);
    for (i = 0; i < NG_FLASH_CHIPS; i++) ng_flash_reset(&m->flash[i]);
    m->cpu_hz = NG_SYSCLK_HZ;
    memset(m->framebuffer, 0, sizeof m->framebuffer);
}

ArmStop ng_machine_run(NgMachine *m, u64 cycles)
{
    /* The CPU runs up to the next timer event at most, then the timers
     * catch up (and may raise an interrupt) before it goes on. */
    u64 end = m->cpu.cycles + cycles;
    ArmStop stop;
    for (;;) {
        u64 next = ng_asic_next_event(&m->asic), now = m->cpu.cycles;
        u64 until = next < end ? next : end;
        stop = arm_run(&m->cpu, until > now ? until - now : 1);
        ng_asic_advance(&m->asic, m->cpu.cycles);
        if (stop != ARM_STOP_BUDGET || m->cpu.cycles >= end) break;
    }
    m->cpu_hz = m->asic.cpu_hz;
    return stop;
}

void ng_machine_set_keys(NgMachine *m, u32 keys)
{
    u32 changed = m->keys ^ keys;
    int k;
    for (k = 0; k < NG_KEY_COUNT; k++)
        if (changed & NG_KEY_BIT(k))
            ng_log(NG_LOG_TRACE, "key %s %s", ng_key_name((NgKey)k),
                   (keys & NG_KEY_BIT(k)) ? "down" : "up");
    /* The keypad controller will sample this when the guest scans. */
    m->keys = keys;
}

const char *ng_key_name(NgKey k)
{
    static const char *const names[NG_KEY_COUNT] = {
        "up", "down", "left", "right", "select",
        "left softkey", "right softkey", "send", "end", "menu", "C", "edit", "power",
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"
    };
    return (unsigned)k < NG_KEY_COUNT ? names[k] : "?";
}
