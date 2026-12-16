/* Tests for the NOR flash command engine (flash.c). */
#include "test.h"
#include "flash.h"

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
    CHECK_EQ("autoselect maker", ng_bus_read(&bus, 0x0000, 2, NULL), 0x0001u);    /* maker ID */
    cmd(&bus, 0, 0xF0);
    CHECK_EQ("F0 resets to array", ng_bus_read(&bus, 0x0000, 2, NULL), 0xFFFFu);

    ng_flash_free(&f);
}
