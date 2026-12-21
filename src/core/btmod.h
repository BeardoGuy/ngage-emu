/* ngage-emu: the Bluetooth module (N430, LRB-2) as the phone sees it.
 *
 * The module hangs off the serial bus as device 5 (registers 0xA0-0xBF)
 * and raises interrupt group 3 bit 4. btldd.ldd moves HCI packets through
 * it (see btmod.c for the link). Behind the link sits one of two
 * controllers:
 *   - a stand-in that answers the commands the phone sends at start-up and
 *     Nokia's self-test command, so the start-up tests pass (no radio);
 *   - a real Bluetooth controller of the host (NgBtHost, set by the
 *     frontend): every packet goes to it, except Nokia's vendor commands,
 *     which only the module's own firmware knows and the stand-in answers.
 * The module's own firmware (its 4 Mbit ST M28R400CB flash) is not run
 * yet: it is not part of Nokia's service files (see ACCURACY.md). */
#ifndef NG_BTMOD_H
#define NG_BTMOD_H

#include "ng_types.h"

/* H4 packet types (Bluetooth Core, Vol 4 Part A); the link uses the same. */
#define NG_HCI_COMMAND 1u
#define NG_HCI_ACL     2u
#define NG_HCI_SCO     3u
#define NG_HCI_EVENT   4u

/* The largest ACL payload either side passes [HYP: the stand-in's figure,
 * not read from the module]: the host controller is told to keep its
 * packets to the phone this small, and the phone is told the same. */
#define NG_BT_ACL_MAX 339u
#define NG_BT_PKT_MAX (1u + 4u + 1024u) /* an H4 packet: type, header, data */

/* A real Bluetooth controller. Packets are H4: the type byte, then the
 * HCI packet. send returns 0 when the packet could not be sent; recv
 * returns the length of the next packet the controller sent, 0 for none
 * yet, or -1 when the controller has gone. Both are called from the
 * emulation's thread and must not block. */
typedef struct NgBtHost
{
    void *ctx;
    int (*send)(void *ctx, const u8 *pkt, unsigned len);
    int (*recv)(void *ctx, u8 *buf, unsigned cap);
    const char *name; /* for the log */
} NgBtHost;

/* Raises the module's interrupt (group 3 bit 4). */
typedef void NgBtIrq(void *ctx);

#define NG_BT_QUEUE   16 /* packets waiting for the phone */
#define NG_BT_PENDING 4  /* bridge commands in flight */
#define NG_BT_HELD    8  /* phone commands held behind them */

typedef struct NgBtModule
{
    /* link registers, see btmod.c */
    u16 ctrl, status, reason, hdr;
    u64 reset_at, wake_at;
    u8 in[NG_BT_PKT_MAX + 4]; /* message from the phone */
    u16 in_len;
    u8 out[NG_BT_PKT_MAX * 2 + 8]; /* message to the phone, being read */
    u16 out_len, out_pos;
    u8 len_read; /* the phone has read its length: nothing more joins it */
    /* packets for the phone that wait for the message being read */
    u8 queue[NG_BT_QUEUE][NG_BT_PKT_MAX + 1];
    u16 queue_len[NG_BT_QUEUE];
    u8 queue_head, queue_n;
    u32 dropped;
    /* the host's controller, NULL for the stand-in */
    const NgBtHost *host;
    u64 poll_at; /* next look at it */
    u8 host_lost;
    u16 pending[NG_BT_PENDING]; /* the bridge's own commands, oldest first */
    u8 n_pending;
    u8 held[NG_BT_HELD][260]; /* phone commands waiting behind them */
    u16 held_len[NG_BT_HELD];
    u8 n_held;
    u8 setup;     /* which of its set-up commands is next */
    u8 resetting; /* reset released: done once the bridge's commands are */
    /* what the phone has Bluetooth doing, see ng_bt_active */
    u8 in_flight; /* its commands not yet answered */
    u8 scan;      /* its last Write_Scan_Enable */
    u8 inquiry;   /* an inquiry runs */
    u8 asking;    /* connections and name requests not yet completed */
    u16 links;    /* connections up */
    /* the module's own firmware (btcpu.h), NULL for the stand-in or bridge */
    struct NgBtCpu *fw;
    u64 fw_at;     /* CPU cycle it has run to */
    u64 fw_target; /* the same in its own cycles */
    u64 fw_until;  /* it runs at least to here */
    u8 fw_starting, fw_on, fw_dead;
    /* set by the owner */
    u8 addr[6]; /* the stand-in's address, as printed; zeros for its own */
    NgBtIrq *irq;
    void *irq_ctx;
    u32 hz; /* CPU clock, for timings */
} NgBtModule;

/* Clears the module (as at power-on), keeping host, irq and hz. */
void ng_bt_reset(NgBtModule *b);
void ng_bt_attach(NgBtModule *b, const NgBtHost *host);
/* Has the module run its own firmware, set up with ng_btcpu_init; NULL for
 * the stand-in again. It takes the place of a host controller. */
void ng_bt_attach_firmware(NgBtModule *b, struct NgBtCpu *fw);
/* Register reg (0-31) of serial bus device 5, at CPU cycle now. */
u16 ng_bt_read(NgBtModule *b, u32 reg, u64 now);
void ng_bt_write(NgBtModule *b, u32 reg, u16 v, u64 now);
void ng_bt_advance(NgBtModule *b, u64 now);
/* 1 while the phone has Bluetooth on: a command not yet answered, page or
 * inquiry scan enabled, an inquiry, connection or name request running,
 * or a connection up. Only then is the host's controller looked at. */
int ng_bt_active(const NgBtModule *b);
u64 ng_bt_next_event(const NgBtModule *b); /* ~0 for none */

#endif
