/* ngbox: the box command parser (see box.h). Each command below names
 * where ngflash sends it (tools/ngflash/ufsbox.py, ngflash.py) and what it
 * expects back. "[HYP]" marks a meaning guessed from the capture. */
#include "box.h"

#include <string.h>

#define END 0x72u /* every box answer ends with it */

static void say(NgBox *b, const uint8_t *data, uint32_t len)
{
    b->reply(b->reply_ctx, data, len);
}

static void say1(NgBox *b, uint8_t v)
{
    say(b, &v, 1);
}

static void say_status(NgBox *b, uint8_t status)
{
    uint8_t r[2] = { status, END };
    say(b, r, 2);
}

static uint32_t u24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

/* The whole length of the command that starts b->cmd, once enough of it
 * is there to tell; 0 while more is needed, 0xFFFFFFFF for a byte that
 * starts no known command. */
static uint32_t command_length(const NgBox *b)
{
    const uint8_t *c = b->cmd;
    switch (c[0]) {
    case 0x3F: /* hello */
    case 0x56: /* version */
    case 0x78: /* session start: 3E */
    case 0x32: /* 72 */
    case 0x58: /* 5A */
    case 0x67: /* phone on */
    case 0x66: /* to pass-through */
    case 0xA5: /* C3 */
        return 1;
    case 0x42: /* line speed, no answer */
    case 0x68: /* line control */
        return 2;
    case 0x62: /* boot ROM hello: 62 FF 02 93 */
        return 4;
    case 0x77: /* read: 77 sel reg u24 */
        return 6;
    case 0x74: /* send: 74 flags u24 data */
        return b->have < 5 ? 0 : 5 + u24(c + 2);
    case 0x7D:
        /* program (ngflash.program_packet): 7D M 00 0A 00, ten bytes of
         * block header, 01 L2 M L1 L0 C2 with L = data length + 1, the
         * data, 5A */
        if (b->have < 21) {
            return 0;
        }
        return 21 + (((uint32_t)c[16] << 16) | ((uint32_t)c[18] << 8) | c[19]);
    default:
        return 0xFFFFFFFFu;
    }
}

static void run(NgBox *b)
{
    const NgLink *l = b->link;
    const uint8_t *c = b->cmd;
    switch (c[0]) {
    case 0x3F:
        say(b, (const uint8_t *)"NG", 2);
        break;
    case 0x56:
    {
        uint8_t v[32];
        size_t n = strlen(NGBOX_VERSION);
        memset(v, ' ', sizeof v);
        memcpy(v, NGBOX_VERSION, n < sizeof v ? n : sizeof v);
        say(b, v, sizeof v);
        break;
    }
    case 0x78:
        say1(b, 0x3E);
        break;
    case 0x32:
        say1(b, END);
        break;
    case 0x58:
        say1(b, 0x5A);
        break;
    case 0xA5:
        say1(b, 0xC3);
        break;
    case 0x42:
        b->speed = c[1];
        break;
    case 0x67:
        l->power_on(l->ctx);
        say1(b, END);
        break;
    case 0x68:
        l->line(l->ctx, c[1]);
        say1(b, END);
        break;
    case 0x66:
        b->mode = NGBOX_PASS_ARMED;
        break;
    case 0x62:
    {
        uint16_t asic = 0;
        if (l->boot_hello(l->ctx, c + 1, 3, &asic)) {
            uint8_t r[4] = { 0x92, (uint8_t)(asic >> 8), (uint8_t)asic, END };
            say(b, r, 4);
        } else {
            /* what the real box answered with a bad contact */
            static const uint8_t bad[4] = { 0x03, 0x00, 0x00, END };
            say(b, bad, 4);
        }
        break;
    }
    case 0x74:
        l->send(l->ctx, c[1], c + 5, u24(c + 2));
        say_status(b, l->status(l->ctx));
        break;
    case 0x77:
    {
        uint32_t n = u24(c + 3), got;
        if (c[1] == 0xFF && c[2] == 0x40) {
            /* 77 FF 40 00 00 00: the status byte alone */
            say_status(b, l->status(l->ctx));
            break;
        }
        if (n > NGBOX_MAX_READ) {
            n = NGBOX_MAX_READ;
        }
        got = l->read(l->ctx, c[1], c[2], b->out, n);
        if (got < n) {
            memset(b->out + got, 0, n - got);
        }
        b->out[n] = l->status(l->ctx);
        b->out[n + 1] = END;
        say(b, b->out, n + 2);
        break;
    }
    case 0x7D:
    {
        uint32_t len = b->need - 22;
        uint8_t st = l->status(l->ctx);
        if (c[b->need - 1] != 0x5A || c[15] != 0x01 || c[20] != 0xC2) {
            b->errors++;
            say_status(b, (uint8_t)(st & 0x7Fu));
            break;
        }
        st = l->program(l->ctx, c + 5, c + 21, len) ? (uint8_t)(st | 0x80u) : (uint8_t)(st & 0x7Fu);
        say_status(b, st);
        break;
    }
    }
}

void ngbox_init(NgBox *b, const NgLink *link, NgReply reply, void *reply_ctx)
{
    memset(b, 0, sizeof *b);
    b->link = link;
    b->reply = reply;
    b->reply_ctx = reply_ctx;
    b->mode = NGBOX_COMMANDS;
    b->speed = 0x10;
}

int ngbox_passing(const NgBox *b)
{
    return b->mode == NGBOX_PASS_THROUGH;
}

void ngbox_dtr(NgBox *b, int on)
{
    if (!on && b->mode != NGBOX_COMMANDS) {
        b->mode = NGBOX_COMMANDS;
        b->have = 0;
        b->need = 0;
    }
}

void ngbox_feed(NgBox *b, const uint8_t *data, uint32_t len)
{
    while (len > 0) {
        if (b->mode == NGBOX_PASS_THROUGH) {
            b->link->fbus_tx(b->link->ctx, data, len);
            return;
        }
        if (b->mode == NGBOX_PASS_ARMED) {
            /* ufsbox.repower_off: 66, FTDI to 115200, A5 answered by C3;
             * then the line is the phone's FBUS */
            if (*data == 0xA5) {
                say1(b, 0xC3);
                b->mode = NGBOX_PASS_THROUGH;
            }
            data++;
            len--;
            continue;
        }
        b->cmd[b->have++] = *data++;
        len--;
        if (b->need == 0) {
            b->need = command_length(b);
            if (b->need == 0xFFFFFFFFu || b->need > NGBOX_MAX_COMMAND) {
                b->errors++; /* not a command: drop the byte */
                b->have = 0;
                b->need = 0;
                continue;
            }
        }
        if (b->need != 0 && b->have >= b->need) {
            run(b);
            b->have = 0;
            b->need = 0;
        }
    }
}
