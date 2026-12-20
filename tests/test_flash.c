/* Tests for the NOR flash command engine (flash.c). */
#include "flash.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

static u8 array[0x10000];

static void cmd(NgBus *bus, u32 word, u16 v)
{
    ng_bus_write(bus, word * 2u, v, 2, NULL);
}

static void program(NgBus *bus, u32 addr, u16 v)
{
    cmd(bus, 0x555, 0xAA);
    cmd(bus, 0x2AA, 0x55);
    cmd(bus, 0x555, 0xA0);
    ng_bus_write(bus, addr, v, 2, NULL);
}

/* Erases the sector holding `addr` (AA 55 80 AA 55 30). */
static void erase(NgBus *bus, u32 addr)
{
    cmd(bus, 0x555, 0xAA);
    cmd(bus, 0x2AA, 0x55);
    cmd(bus, 0x555, 0x80);
    cmd(bus, 0x555, 0xAA);
    cmd(bus, 0x2AA, 0x55);
    ng_bus_write(bus, addr, 0x30, 2, NULL);
}

/* The top 64 KB are four 16 KB boot sectors, the rest 64 KB sectors:
 * ENOS's settings store moves between neighbouring 16 KB sectors, and the
 * C: drive's driver erases 0x7E0000-0x7EFFFF as one sector. */
static void test_flash_sectors(void)
{
    const u32 size = 0x00800000u;
    u8 *big = (u8 *)malloc(size);
    NgBus bus;
    NgFlash f;
    if (!big) {
        CHECK_EQ("8 MB for the sector test", 0, 1);
        return;
    }
    memset(big, 0x00, size);
    memset(&f, 0, sizeof f);
    ng_bus_init(&bus);
    ng_flash_map(&f, &bus, "flash", 0, big, size, 1, 1);
    erase(&bus, 0x7F4000);
    CHECK_EQ("boot sector erased", ng_bus_read(&bus, 0x7F4000, 2, NULL), 0xFFFFu);
    CHECK_EQ("boot sector end erased", ng_bus_read(&bus, 0x7F7FFE, 2, NULL), 0xFFFFu);
    CHECK_EQ("sector below kept", ng_bus_read(&bus, 0x7F3FFE, 2, NULL), 0u);
    CHECK_EQ("sector above kept", ng_bus_read(&bus, 0x7F8000, 2, NULL), 0u);
    erase(&bus, 0x7D2000);
    CHECK_EQ("64 KB sector erased", ng_bus_read(&bus, 0x7D0000, 2, NULL), 0xFFFFu);
    CHECK_EQ("64 KB sector end erased", ng_bus_read(&bus, 0x7DFFFE, 2, NULL), 0xFFFFu);
    CHECK_EQ("first boot sector kept", ng_bus_read(&bus, 0x7F0000, 2, NULL), 0u);
    erase(&bus, 0x7E0000);
    CHECK_EQ("0x7E0000 is a 64 KB sector", ng_bus_read(&bus, 0x7EFFFE, 2, NULL), 0xFFFFu);
    CHECK_EQ("the boot sectors start at 0x7F0000", ng_bus_read(&bus, 0x7F0000, 2, NULL), 0u);
    ng_flash_free(&f);
    free(big);
}

void test_flash(void)
{
    NgBus bus;
    NgFlash f;
    memset(array, 0xFF, sizeof array);
    memset(&f, 0, sizeof f);
    ng_bus_init(&bus);
    ng_flash_map(&f, &bus, "flash", 0, array, sizeof array, 1, 1);

    /* A program's data cycle takes any value, even the reset commands'
     * 0x00FF and 0x00F0 (ENOS's settings store programs 0x00FF). */
    program(&bus, 0x1000, 0x00FF);
    CHECK_EQ("program 00FF", ng_bus_read(&bus, 0x1000, 2, NULL), 0x00FFu);
    program(&bus, 0x1002, 0x00F0);
    CHECK_EQ("program 00F0", ng_bus_read(&bus, 0x1002, 2, NULL), 0x00F0u);

    /* NOR programming only clears bits. */
    program(&bus, 0x1000, 0xFF0F);
    CHECK_EQ("bits only clear", ng_bus_read(&bus, 0x1000, 2, NULL), 0x000Fu);

    /* 0x00F0 outside a command returns to reading the array. */
    cmd(&bus, 0x555, 0xAA);
    cmd(&bus, 0x2AA, 0x55);
    cmd(&bus, 0x555, 0x90);
    CHECK_EQ("autoselect maker", ng_bus_read(&bus, 0x0000, 2, NULL), 0x0001u); /* maker ID */
    cmd(&bus, 0, 0xF0);
    CHECK_EQ("F0 resets to array", ng_bus_read(&bus, 0x0000, 2, NULL), 0xFFFFu);

    /* A sector erase takes its time; meanwhile the bank reads status:
     * DQ7 0, DQ3 1 and DQ6 toggling on every read. Erase suspend (B0)
     * stops the clock and resume (30) restarts it. */
    {
        u64 now = 0;
        u32 hz = 1000000u, s1, s2;
        ng_flash_set_clock(&f, &now, &hz);
        program(&bus, 0x2000, 0x1234);
        /* [DS] The word program takes 11.5 us: meanwhile its bank reads
         * DQ7 = the datum's complement, DQ6 toggling, and ignores
         * commands; other banks read the array. */
        s1 = ng_bus_read(&bus, 0x2000, 2, NULL);
        s2 = ng_bus_read(&bus, 0x2002, 2, NULL);
        CHECK_EQ("program: DQ7 complement", s1 & 0x80u, 0x80u);
        CHECK_EQ("program: DQ6 toggles", (s1 ^ s2) & 0x40u, 0x40u);
        CHECK_EQ("program: other bank reads array", ng_bus_read(&bus, 0x200000, 2, NULL), 0xFFFFu);
        cmd(&bus, 0, 0xF0);
        CHECK_EQ("program: reset ignored", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0x80u);
        now = 10u;
        CHECK_EQ("program: still busy at 10 us", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0x80u);
        now = 12u;
        CHECK_EQ("program done", ng_bus_read(&bus, 0x2000, 2, NULL), 0x1234u);
        cmd(&bus, 0x555, 0xAA);
        cmd(&bus, 0x2AA, 0x55);
        cmd(&bus, 0x555, 0x80);
        cmd(&bus, 0x555, 0xAA);
        cmd(&bus, 0x2AA, 0x55);
        ng_bus_write(&bus, 0x2000, 0x30, 2, NULL);
        s1 = ng_bus_read(&bus, 0x2000, 2, NULL);
        s2 = ng_bus_read(&bus, 0x2000, 2, NULL);
        CHECK_EQ("erase: DQ7 0", s1 & 0x80u, 0u);
        CHECK_EQ("erase: DQ3 1", s1 & 0x08u, 0x08u);
        CHECK_EQ("erase: DQ6 toggles", (s1 ^ s2) & 0x40u, 0x40u);
        now = 100000u;
        ng_bus_write(&bus, 0x2000, 0xB0, 2, NULL);
        now = 900000u;
        CHECK_EQ("suspended: DQ7 1", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0x80u);
        ng_bus_write(&bus, 0x2000, 0x30, 2, NULL);
        now = 900000u + 290000u;
        CHECK_EQ("resumed: still erasing", ng_bus_read(&bus, 0x2000, 2, NULL) & 0x80u, 0u);
        now = 900000u + 310000u;
        CHECK_EQ("erase done", ng_bus_read(&bus, 0x2000, 2, NULL), 0xFFFFu);
    }

    ng_flash_free(&f);
    test_flash_sectors();
}
