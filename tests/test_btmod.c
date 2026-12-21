/* The Bluetooth module's link and its bridge to a host controller (btmod.h). */
#include "btmod.h"
#include "test.h"

#include <string.h>

#define HZ 26000000u

static NgBtModule g_bt;
static int g_irqs;

/* A host controller that records what it is sent and answers from a list. */
typedef struct FakeHost
{
    u8 sent[16][64];
    unsigned sent_len[16], n_sent;
    u8 reply[16][64];
    unsigned reply_len[16], n_reply, next_reply;
    unsigned n_recv; /* times looked at */
} FakeHost;

static FakeHost g_fake;

static int fake_send(void *ctx, const u8 *pkt, unsigned len)
{
    FakeHost *f = (FakeHost *)ctx;
    if (f->n_sent < 16 && len <= 64) {
        memcpy(f->sent[f->n_sent], pkt, len);
        f->sent_len[f->n_sent] = len;
    }
    f->n_sent++;
    return 1;
}

static int fake_recv(void *ctx, u8 *buf, unsigned cap)
{
    FakeHost *f = (FakeHost *)ctx;
    unsigned n;
    f->n_recv++;
    if (f->next_reply >= f->n_reply) {
        return 0;
    }
    n = f->reply_len[f->next_reply];
    if (n > cap) {
        return -1;
    }
    memcpy(buf, f->reply[f->next_reply++], n);
    return (int)n;
}

static const NgBtHost g_host = { &g_fake, fake_send, fake_recv, "the fake controller" };

static void fake_reply(const u8 *pkt, unsigned len)
{
    memcpy(g_fake.reply[g_fake.n_reply], pkt, len);
    g_fake.reply_len[g_fake.n_reply++] = len;
}

static void irq(void *ctx)
{
    (void)ctx;
    g_irqs++;
}

static void start(const NgBtHost *host)
{
    memset(&g_bt, 0, sizeof g_bt);
    memset(&g_fake, 0, sizeof g_fake);
    g_bt.irq = irq;
    g_bt.hz = HZ;
    g_irqs = 0;
    ng_bt_attach(&g_bt, host);
    ng_bt_reset(&g_bt);
}

/* Runs until the module reports its reset done. */
static void wait_reset(u64 *now)
{
    while (!(g_bt.status & 0x0080u) && *now < 100000000u) {
        *now += 1000;
        ng_bt_advance(&g_bt, *now);
    }
}

/* Releases reset and waits for it. */
static void release(u64 *now)
{
    ng_bt_write(&g_bt, 6, 0, *now);
    ng_bt_write(&g_bt, 6, 1, *now);
    wait_reset(now);
}

/* Sends an H4 packet as btldd does: header 0x8000|n, words, 0xC000|n. */
static void phone_send(const u8 *h4, unsigned len, u64 now)
{
    u8 msg[64];
    unsigned n = 0, i;
    msg[n++] = h4[0];
    msg[n++] = 0;
    memcpy(msg + n, h4 + 1, len - 1);
    n += len - 1;
    ng_bt_write(&g_bt, 8, (u16)(0x8000u | n), now);
    for (i = 0; i < n; i += 2) {
        ng_bt_write(&g_bt, 0, (u16)(msg[i] << 8 | (i + 1 < n ? msg[i + 1] : 0)), now);
    }
    ng_bt_write(&g_bt, 8, (u16)(0xC000u | n), now);
}

/* Reads the waiting message as btldd does; returns its length. */
static unsigned phone_read(u8 *out, u64 now)
{
    unsigned n, i;
    if (!(g_bt.status & 0x0010u)) {
        return 0;
    }
    n = ng_bt_read(&g_bt, 1, now);
    for (i = 0; i < n; i += 2) {
        u16 w = ng_bt_read(&g_bt, 0, now);
        out[i] = (u8)(w >> 8);
        if (i + 1 < n) {
            out[i + 1] = (u8)w;
        }
    }
    return n;
}

static void test_standin(void)
{
    static const u8 bufsize[] = { 1, 0x05, 0x10, 0 };
    static const u8 selftest[] = { 1, 0x03, 0xFC, 5, 0, 1, 0, 0, 7 };
    u8 m[128];
    u64 now = 0;
    unsigned n;
    start(NULL);
    release(&now);
    CHECK_EQ("bt stand-in: reset done", g_bt.status & 0x0080u, 0x0080u);
    CHECK_EQ("bt stand-in: reason", ng_bt_read(&g_bt, 9, now), 8);
    phone_send(bufsize, sizeof bufsize, now);
    n = phone_read(m, now);
    CHECK_EQ("bt stand-in: buffer size answer", n, 2 + 13);
    CHECK_EQ("bt stand-in: event", m[0], 4);
    CHECK_EQ("bt stand-in: command complete", m[2], 0x0E);
    CHECK_EQ("bt stand-in: ACL length", m[8] | m[9] << 8, NG_BT_ACL_MAX);
    /* the self-test's two answers come in one message */
    phone_send(selftest, sizeof selftest, now);
    n = phone_read(m, now);
    CHECK_EQ("bt stand-in: self-test answers", n, (2 + 6) + (2 + 9));
    CHECK_EQ("bt stand-in: vendor event", m[8 + 2], 0xFF);
    CHECK_EQ("bt stand-in: test id", m[8 + 2 + 4], 1);
    CHECK_EQ("bt stand-in: test passed", m[8 + 2 + 5], 0);
    CHECK_EQ("bt stand-in: nothing more", g_bt.status & 0x0010u, 0);
}

static void test_bridge(void)
{
    static const u8 reset_done[] = { 4, 0x0E, 4, 1, 0x03, 0x0C, 0 };
    static const u8 hbs_done[] = { 4, 0x0E, 4, 1, 0x33, 0x0C, 0 };
    static const u8 bufsize[] = { 1, 0x05, 0x10, 0 };
    static const u8 bufsize_done[] = { 4, 0x0E, 11, 1, 0x05, 0x10, 0, 0xFD, 0x03, 0x40, 8, 0, 8, 0 };
    static const u8 selftest[] = { 1, 0x03, 0xFC, 5, 0, 1, 0, 0, 7 };
    static const u8 acl_out[] = { 2, 0x01, 0x20, 3, 0, 0xAA, 0xBB, 0xCC };
    static const u8 acl_in[] = { 2, 0x01, 0x20, 2, 0, 0x11, 0x22 };
    u8 m[128];
    u64 now = 0;
    unsigned n;
    start(&g_host);
    fake_reply(reset_done, sizeof reset_done);
    fake_reply(hbs_done, sizeof hbs_done);
    /* the phone's command waits until the bridge's own are done */
    ng_bt_write(&g_bt, 6, 0, now);
    ng_bt_write(&g_bt, 6, 1, now);
    CHECK_EQ("bt bridge: reset sent", g_fake.n_sent, 2);
    CHECK_EQ("bt bridge: HCI_Reset", g_fake.sent[0][1] | g_fake.sent[0][2] << 8, 0x0C03);
    CHECK_EQ("bt bridge: Host_Buffer_Size", g_fake.sent[1][1] | g_fake.sent[1][2] << 8, 0x0C33);
    CHECK_EQ("bt bridge: host ACL length", g_fake.sent[1][4] | g_fake.sent[1][5] << 8, NG_BT_ACL_MAX);
    CHECK_EQ("bt bridge: reset not done yet", g_bt.status & 0x0080u, 0);
    wait_reset(&now);
    CHECK_EQ("bt bridge: reset done once answered", g_bt.status & 0x0080u, 0x0080u);
    CHECK_EQ("bt bridge: its answers stay out", g_bt.status & 0x0010u, 0);
    /* commands go through; the buffer size is capped */
    phone_send(bufsize, sizeof bufsize, now);
    CHECK_EQ("bt bridge: command forwarded", g_fake.n_sent, 3);
    fake_reply(bufsize_done, sizeof bufsize_done);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    n = phone_read(m, now);
    CHECK_EQ("bt bridge: answer passed on", n, 2 + 13);
    CHECK_EQ("bt bridge: ACL length capped", m[8] | m[9] << 8, NG_BT_ACL_MAX);
    CHECK_EQ("bt bridge: ACL count kept", m[11], 8);
    /* Nokia's vendor command stays with the stand-in */
    phone_send(selftest, sizeof selftest, now);
    CHECK_EQ("bt bridge: vendor command not forwarded", g_fake.n_sent, 3);
    n = phone_read(m, now);
    CHECK_EQ("bt bridge: vendor command answered", m[8 + 2], 0xFF);
    /* ACL data both ways, over a connection taken as up */
    g_bt.links = 1;
    phone_send(acl_out, sizeof acl_out, now);
    CHECK_EQ("bt bridge: ACL forwarded", g_fake.n_sent, 4);
    CHECK_EQ("bt bridge: ACL as sent", memcmp(g_fake.sent[3], acl_out, sizeof acl_out), 0);
    fake_reply(acl_in, sizeof acl_in);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    n = phone_read(m, now);
    CHECK_EQ("bt bridge: ACL to the phone", n, 2 + 6);
    CHECK_EQ("bt bridge: ACL type", m[0], 2);
    CHECK_EQ("bt bridge: ACL data", m[7], 0x22);
}

/* A packet that comes while the phone reads a message waits for the next. */
static void test_queue(void)
{
    static const u8 ev1[] = { 4, 0x0E, 4, 1, 0x16, 0x0C, 0 };
    static const u8 ev2[] = { 4, 0x0E, 4, 1, 0x18, 0x0C, 0 };
    static const u8 done[] = { 4, 0x0E, 4, 1, 0x03, 0x0C, 0 };
    static const u8 done2[] = { 4, 0x0E, 4, 1, 0x33, 0x0C, 0 };
    u8 m[64];
    u64 now = 0;
    unsigned n;
    start(&g_host);
    fake_reply(done, sizeof done);
    fake_reply(done2, sizeof done2);
    release(&now);
    g_bt.links = 1; /* Bluetooth on: the controller is looked at */
    fake_reply(ev1, sizeof ev1);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    n = ng_bt_read(&g_bt, 1, now); /* the phone has its length */
    CHECK_EQ("bt queue: first length", n, 8);
    fake_reply(ev2, sizeof ev2);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    ng_bt_read(&g_bt, 0, now);
    ng_bt_read(&g_bt, 0, now);
    ng_bt_read(&g_bt, 0, now);
    ng_bt_read(&g_bt, 0, now);
    CHECK_EQ("bt queue: second message waiting", g_bt.status & 0x0010u, 0x0010u);
    n = phone_read(m, now);
    CHECK_EQ("bt queue: second message", n, 8);
    CHECK_EQ("bt queue: its opcode", m[5], 0x18);
}

/* With Bluetooth off the host's controller is left alone; scans, links
 * and commands waiting for answers make it active. */
static void test_active(void)
{
    static const u8 done[] = { 4, 0x0E, 4, 1, 0x03, 0x0C, 0 };
    static const u8 done2[] = { 4, 0x0E, 4, 1, 0x33, 0x0C, 0 };
    static const u8 scan_on[] = { 1, 0x1A, 0x0C, 1, 3 };
    static const u8 scan_off[] = { 1, 0x1A, 0x0C, 1, 0 };
    static const u8 scan_done[] = { 4, 0x0E, 4, 1, 0x1A, 0x0C, 0 };
    static const u8 connect[] = { 1, 0x05, 0x04, 13, 1, 2, 3, 4, 5, 6, 0x18, 0xCC, 1, 0, 0, 0, 1 };
    static const u8 connect_status[] = { 4, 0x0F, 4, 0, 1, 0x05, 0x04 };
    static const u8 conn_done[] = { 4, 0x03, 11, 0, 0x01, 0x00, 1, 2, 3, 4, 5, 6, 1, 0 };
    static const u8 disconn_done[] = { 4, 0x05, 4, 0, 0x01, 0x00, 0x13 };
    u8 m[64];
    u64 now = 0;
    unsigned seen;
    start(&g_host);
    fake_reply(done, sizeof done);
    fake_reply(done2, sizeof done2);
    release(&now);
    CHECK_EQ("bt active: off after reset", ng_bt_active(&g_bt), 0);
    seen = g_fake.n_recv;
    now += 100000000u;
    ng_bt_advance(&g_bt, now);
    CHECK_EQ("bt active: controller left alone while off", g_fake.n_recv, seen);
    CHECK_EQ("bt active: no event due while off", ng_bt_next_event(&g_bt) == ~(u64)0, 1);
    phone_send(scan_on, sizeof scan_on, now);
    CHECK_EQ("bt active: on with scans", ng_bt_active(&g_bt), 1);
    fake_reply(scan_done, sizeof scan_done);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    phone_read(m, now);
    CHECK_EQ("bt active: still on once answered", ng_bt_active(&g_bt), 1);
    phone_send(scan_off, sizeof scan_off, now);
    fake_reply(scan_done, sizeof scan_done);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    phone_read(m, now);
    CHECK_EQ("bt active: off with scans off", ng_bt_active(&g_bt), 0);
    phone_send(connect, sizeof connect, now);
    fake_reply(connect_status, sizeof connect_status);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    phone_read(m, now);
    CHECK_EQ("bt active: on while connecting", ng_bt_active(&g_bt), 1);
    fake_reply(conn_done, sizeof conn_done);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    phone_read(m, now);
    CHECK_EQ("bt active: one link", g_bt.links, 1);
    CHECK_EQ("bt active: on with a link", ng_bt_active(&g_bt), 1);
    fake_reply(disconn_done, sizeof disconn_done);
    now += 100000;
    ng_bt_advance(&g_bt, now);
    phone_read(m, now);
    CHECK_EQ("bt active: off once the link is down", ng_bt_active(&g_bt), 0);
}

void test_btmod(void)
{
    test_standin();
    test_bridge();
    test_queue();
    test_active();
}
