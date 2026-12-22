/* ngbox: the box command set that tools/ngflash speaks, on a Raspberry Pi
 * Pico instead of a Twister / UFS3 box.
 *
 * This part is plain C with no Pico SDK in it: it takes the bytes the PC
 * sends over USB, splits them into box commands and answers them the way
 * ufsbox.py expects (docs/FLASHING.md, section 8, and tools/ngflash/
 * ufsbox.py). Everything that touches the phone goes through NgLink, so
 * the parser is tested on the PC (test/test_box.c) with a stand-in phone.
 *
 * What the PC side expects is known from a USB capture of UFS and from
 * ngflash, which works with the real box. What the box does on the wires
 * to the phone for each command is NOT known yet: see link_pico.c and
 * docs/PICO-BOX.md, "Capture plan". */
#ifndef NGBOX_BOX_H
#define NGBOX_BOX_H

#include <stdint.h>

/* The phone side. Every function may block for as long as the phone
 * needs; the PC waits for the answer. */
typedef struct NgLink
{
    void *ctx;
    /* 0x67: switch the phone's supply on (after a short off time) and
     * pulse IBI, so the phone starts. */
    void (*power_on)(void *ctx);
    /* 0x68 nn: one of the box's line controls. [HYP] which line. */
    void (*line)(void *ctx, uint8_t value);
    /* 0x62 a b c: wake the phone's boot ROM. Returns 1 and the 16-bit
     * ASIC ID (0x0082 on a NEM-4) when it answered. */
    int (*boot_hello)(void *ctx, const uint8_t *args, int nargs, uint16_t *asic);
    /* 0x74 flags len data: bytes for the phone. */
    void (*send)(void *ctx, uint8_t flags, const uint8_t *data, uint32_t len);
    /* 0x77 sel reg len: len bytes from the phone; returns how many came. */
    uint32_t (*read)(void *ctx, uint8_t sel, uint8_t reg, uint8_t *data, uint32_t len);
    /* The status byte the box adds to most answers (C3, E3, A3, 83 seen). */
    uint8_t (*status)(void *ctx);
    /* 0x7D: one 0x14 block (10 header bytes, then the data). Returns 1 if
     * the phone took it. */
    int (*program)(void *ctx, const uint8_t *header, const uint8_t *data, uint32_t len);
    /* Pass-through after 0x66: bytes from the PC go to the phone's FBUS. */
    void (*fbus_tx)(void *ctx, const uint8_t *data, uint32_t len);
} NgLink;

/* Bytes for the PC. */
typedef void (*NgReply)(void *ctx, const uint8_t *data, uint32_t len);

enum
{
    NGBOX_COMMANDS,    /* box commands from the PC */
    NGBOX_PASS_ARMED,  /* after 0x66: the next 0xA5 is answered with 0xC3 */
    NGBOX_PASS_THROUGH /* the PC talks to the phone's FBUS directly */
};

/* Large enough for the flash algorithm (25,448 bytes for NEM-4), the
 * largest thing ngflash sends in one command. */
#define NGBOX_MAX_COMMAND (40u * 1024u)
#define NGBOX_MAX_READ    0x400u

typedef struct NgBox
{
    const NgLink *link;
    NgReply reply;
    void *reply_ctx;
    int mode;
    uint8_t speed; /* the last 0x42 argument: 0x10 commands, 0x00 flashing */
    uint32_t have;
    uint32_t need; /* 0 until the command's length is known */
    uint32_t errors;
    uint8_t cmd[NGBOX_MAX_COMMAND];
    uint8_t out[NGBOX_MAX_READ + 2];
} NgBox;

void ngbox_init(NgBox *b, const NgLink *link, NgReply reply, void *reply_ctx);
/* Bytes from the PC, as they come (any split). */
void ngbox_feed(NgBox *b, const uint8_t *data, uint32_t len);
/* The PC's DTR line. Dropping it ends pass-through: ngflash toggles DTR
 * before every command sequence (ufsbox.repower_off, session_start). */
void ngbox_dtr(NgBox *b, int on);
/* Whether bytes from the phone's FBUS go straight to the PC. */
int ngbox_passing(const NgBox *b);

/* The answer to 0x56. Not the Twister's: ngflash tells the two apart by
 * it and skips the Twister's own identification. */
#define NGBOX_VERSION "ngbox-pico 0.1, phone link unverified"

#endif
