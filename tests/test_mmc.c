/* MMC host controller and card: command timing, responses, time-outs. */
#include "mmc.h"
#include "test.h"

#include <string.h>

/* Issues command idx with argument arg and response format bits ctrl at
 * cycle now, then finishes it. Returns the status register. */
static u32 command(NgMmc *m, u32 idx, u32 arg, u32 ctrl, u64 now)
{
    ng_mmc_write(m, 0x1C, idx, now);
    ng_mmc_write(m, 0x20, arg, now);
    ng_mmc_write(m, 0x08, 0, now);
    ng_mmc_write(m, 0x04, ctrl | 1u, now);
    ng_mmc_advance(m, ng_mmc_next_event(m));
    return ng_mmc_read(m, 0x18);
}

void test_mmc(void)
{
    NgMmc m;
    u32 st;
    int i;

    /* Empty slot: a command with a response times out. */
    ng_mmc_reset(&m);
    CHECK_EQ("mmc idle", ng_mmc_next_event(&m) == ~(u64)0, 1);
    CHECK_EQ("mmc cmd idle line", ng_mmc_line(&m, NG_MMC_SRC_CMD_IDLE), 1);
    ng_mmc_write(&m, 0x1C, 1, 100);
    ng_mmc_write(&m, 0x04, 0x49, 100);
    CHECK_EQ("mmc start reads 0", ng_mmc_read(&m, 0x04) & 1u, 0);
    CHECK_EQ("mmc busy", ng_mmc_read(&m, 0x18) & 8u, 8);
    CHECK_EQ("mmc not idle", ng_mmc_line(&m, NG_MMC_SRC_CMD_IDLE), 0);
    ng_mmc_advance(&m, ng_mmc_next_event(&m) - 1);
    CHECK_EQ("mmc still busy", ng_mmc_read(&m, 0x18) & 8u, 8);
    ng_mmc_advance(&m, ng_mmc_next_event(&m));
    st = ng_mmc_read(&m, 0x18);
    CHECK_EQ("mmc empty: timeout", st & 0x148u, 0x40);

    /* A card: CMD0, CMD1 (R3), CMD2 (R2), CMD3 (R1), CMD9 (R2). */
    ng_mmc_reset(&m);
    m.present = 1;
    for (i = 0; i < 16; i++) {
        m.cid[i] = (u8)(0x10 + i);
        m.csd[i] = (u8)(0x80 + i);
    }
    st = command(&m, 0, 0, 0x00, 1000);
    CHECK_EQ("mmc cmd0 no response", st & 0x148u, 0);
    st = command(&m, 1, 0x80008000u, 0x48, 5000);
    CHECK_EQ("mmc cmd1 response", st & 0x148u, 0x100);
    CHECK_EQ("mmc cmd1 ready line", ng_mmc_line(&m, NG_MMC_SRC_CMD_RDY), 1);
    CHECK_EQ("mmc ocr", ng_mmc_read(&m, 0x20), 0x80FF8000u);
    CHECK_EQ("mmc ocr read clears", ng_mmc_read(&m, 0x18) & 0x100u, 0);
    st = command(&m, 2, 0, 0x0C, 10000);
    CHECK_EQ("mmc cmd2 response", st & 0x148u, 0x100);
    CHECK_EQ("mmc cid word 0", ng_mmc_read(&m, 0x20), 0x10111213u);
    CHECK_EQ("mmc cid word 1", ng_mmc_read(&m, 0x20), 0x14151617u);
    CHECK_EQ("mmc cid word 2", ng_mmc_read(&m, 0x20), 0x18191A1Bu);
    CHECK_EQ("mmc cid word 3", ng_mmc_read(&m, 0x20), 0x1C1D1E1Fu);
    st = command(&m, 3, 0x00010000u, 0x04, 15000);
    CHECK_EQ("mmc cmd3 response", st & 0x148u, 0x100);
    (void)ng_mmc_read(&m, 0x20);
    st = command(&m, 9, 0x00010000u, 0x0C, 20000);
    CHECK_EQ("mmc cmd9 response", st & 0x148u, 0x100);
    CHECK_EQ("mmc csd word 0", ng_mmc_read(&m, 0x20), 0x80818283u);
    /* CMD9 to another address is not answered. */
    for (i = 0; i < 3; i++) {
        (void)ng_mmc_read(&m, 0x20);
    }
    st = command(&m, 9, 0x00020000u, 0x0C, 25000);
    CHECK_EQ("mmc cmd9 wrong rca", st & 0x148u, 0x40);
}
