/* Host test of ngbox's command parser: the byte sequences ngflash sends
 * (tools/ngflash/ufsbox.py, ngflash.py) against a stand-in phone, fed in
 * odd-sized pieces as USB would deliver them. */
#include "box.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;

#define CHECK(what, cond)                                        \
    do {                                                         \
        checks++;                                                \
        if (!(cond)) {                                           \
            fails++;                                             \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); \
        }                                                        \
    } while (0)

/* what the PC got back */
static uint8_t got[4096];
static uint32_t ngot;

static void to_pc(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    memcpy(got + ngot, data, len);
    ngot += len;
}

/* the stand-in phone */
static int powered, line_value = -1, programmed, sent_flags = -1;
static uint32_t sent_len, fbus_len, prog_len;
static uint8_t prog_header[10];

static void m_power_on(void *ctx)
{
    (void)ctx;
    powered++;
}
static void m_line(void *ctx, uint8_t v)
{
    (void)ctx;
    line_value = v;
}
static int m_boot_hello(void *ctx, const uint8_t *args, int nargs, uint16_t *asic)
{
    (void)ctx;
    if (nargs != 3 || args[0] != 0xFF || args[1] != 0x02 || args[2] != 0x93) {
        return 0;
    }
    *asic = 0x0082;
    return 1;
}
static void m_send(void *ctx, uint8_t flags, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)data;
    sent_flags = flags;
    sent_len = len;
}
static uint32_t m_read(void *ctx, uint8_t sel, uint8_t reg, uint8_t *data, uint32_t len)
{
    uint32_t i;
    (void)ctx;
    (void)sel;
    (void)reg;
    for (i = 0; i < len && i < 2; i++) {
        data[i] = (uint8_t)(0x96 + i);
    }
    return i; /* fewer than asked when len > 2 */
}
static uint8_t m_status(void *ctx)
{
    (void)ctx;
    return 0xE3;
}
static int m_program(void *ctx, const uint8_t *header, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)data;
    memcpy(prog_header, header, 10);
    prog_len = len;
    programmed++;
    return 1;
}
static void m_fbus_tx(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)data;
    fbus_len += len;
}

static const NgLink phone = {
    0,
    m_power_on,
    m_line,
    m_boot_hello,
    m_send,
    m_read,
    m_status,
    m_program,
    m_fbus_tx,
};

static NgBox box;

/* feed in pieces of 1, 2, 3, ... bytes */
static void feed(const uint8_t *data, uint32_t len)
{
    uint32_t step = 1;
    ngot = 0;
    while (len > 0) {
        uint32_t n = step < len ? step : len;
        ngbox_feed(&box, data, n);
        data += n;
        len -= n;
        step = step % 7 + 1;
    }
}

static int nibble(char c)
{
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

static int answer(const char *hex)
{
    uint32_t i, n = (uint32_t)strlen(hex) / 2;
    if (n != ngot) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (got[i] != (uint8_t)(nibble(hex[2 * i]) * 16 + nibble(hex[2 * i + 1]))) {
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    static uint8_t big[30000];
    ngbox_init(&box, &phone, to_pc, 0);

    { /* ngflash's own identification of a Pico box */
        static const uint8_t c[] = { 0x56 };
        feed(c, sizeof c);
        CHECK("version", ngot == 32 && memcmp(got, "ngbox-pico", 10) == 0);
    }
    { /* ufsbox.session_start: 78, 42 00, 32, 67 */
        static const uint8_t c[] = { 0x78, 0x42, 0x00, 0x32, 0x67 };
        feed(c, sizeof c);
        CHECK("session start", answer("3e7272"));
        CHECK("phone on", powered == 1);
        CHECK("speed", box.speed == 0x00);
    }
    { /* boot_rom_hello */
        static const uint8_t c[] = { 0x62, 0xFF, 0x02, 0x93 };
        feed(c, sizeof c);
        CHECK("hello", answer("92008272"));
    }
    { /* send(0x80, loader): 74 80 u24 data, answered status 72 */
        uint32_t n = 3176, i;
        big[0] = 0x74;
        big[1] = 0x80;
        big[2] = (uint8_t)(n >> 16);
        big[3] = (uint8_t)(n >> 8);
        big[4] = (uint8_t)n;
        for (i = 0; i < n; i++) {
            big[5 + i] = (uint8_t)i;
        }
        feed(big, 5 + n);
        CHECK("loader answer", answer("e372"));
        CHECK("loader sent", sent_flags == 0x80 && sent_len == n);
    }
    { /* the algorithm, 25,448 bytes in one command */
        uint32_t n = 25448;
        big[1] = 0x0C;
        big[2] = (uint8_t)(n >> 16);
        big[3] = (uint8_t)(n >> 8);
        big[4] = (uint8_t)n;
        feed(big, 5 + n);
        CHECK("algorithm sent", sent_flags == 0x0C && sent_len == n);
    }
    { /* status poll 77 FF 40 00 00 00, then a 1-byte read and a short one */
        static const uint8_t c[] = { 0x77, 0xFF, 0x40, 0, 0, 0, 0x77, 0xFF, 0x80, 0, 0, 1, 0x77, 0, 0xFF, 0, 0, 4 };
        feed(c, sizeof c);
        CHECK("status and reads", answer("e372"
                                         "96e372"
                                         "96970000e372"));
    }
    { /* message 18 (P_Data): 74 22 00 00 02 18 FF */
        static const uint8_t c[] = { 0x74, 0x22, 0, 0, 2, 0x18, 0xFF };
        feed(c, sizeof c);
        CHECK("message", answer("e372") && sent_flags == 0x22 && sent_len == 2);
    }
    { /* program_packet for a 0x2000-byte block at 0x00010000 */
        uint32_t data = 0x2000, l = data + 1, i, k = 0;
        static const uint8_t head[10] = { 0x14, 0x00, 0x01, 0x00, 0x00, 0x12, 0x00, 0x20, 0x00, 0x34 };
        big[k++] = 0x7D;
        big[k++] = 0x7D;
        big[k++] = 0x00;
        big[k++] = 0x0A;
        big[k++] = 0x00;
        memcpy(big + k, head, 10);
        k += 10;
        big[k++] = 0x01;
        big[k++] = (uint8_t)(l >> 16);
        big[k++] = 0x7D;
        big[k++] = (uint8_t)(l >> 8);
        big[k++] = (uint8_t)l;
        big[k++] = 0xC2;
        for (i = 0; i < data; i++) {
            big[k++] = 0xA5;
        }
        big[k++] = 0x5A;
        feed(big, k);
        CHECK("program answer", answer("e372"));
        CHECK("program block", programmed == 1 && prog_len == data && memcmp(prog_header, head, 10) == 0);
        big[k - 1] = 0x00; /* no end mark: refused, bit 0x80 clear */
        feed(big, k);
        CHECK("bad block", answer("6372") && programmed == 1);
    }
    { /* ufsbox.repower_off: 68 01, 67, 68 00, 68 01, 66, A5 -> C3, then FBUS */
        static const uint8_t c[] = { 0x68, 0x01, 0x67, 0x68, 0x00, 0x68, 0x01, 0x66, 0xA5, 0x1E, 0x00, 0x0C };
        feed(c, sizeof c);
        CHECK("repower", answer("727272"
                                "72"
                                "c3"));
        CHECK("line", line_value == 1);
        CHECK("pass-through", ngbox_passing(&box) && fbus_len == 3);
        ngbox_dtr(&box, 0);
        CHECK("DTR ends it", !ngbox_passing(&box));
    }
    { /* a stray byte is dropped and the next command still works */
        static const uint8_t c[] = { 0x00, 0x58 };
        feed(c, sizeof c);
        CHECK("stray", answer("5a"));
    }
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? EXIT_FAILURE : EXIT_SUCCESS;
}
