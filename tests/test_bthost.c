/* The host Bluetooth controller link (bthost.h): cutting byte streams into
 * HCI packets, and the names it takes. No controller is opened. */
#include "bthost.h"

#include <stdio.h>
#include <string.h>

void test_bthost(int *checks, int *failures);

static int *g_checks, *g_failures;

#define CHECK(name, got, want)                                    \
    do {                                                          \
        long g_ = (long)(got), w_ = (long)(want);                 \
        (*g_checks)++;                                            \
        if (g_ != w_) {                                           \
            (*g_failures)++;                                      \
            printf("FAIL %s: got %lX, want %lX\n", name, g_, w_); \
        }                                                         \
    } while (0)

/* A USB event pipe: no type bytes, packets split across transfers. */
static void test_pipe(void)
{
    u8 s[64], pkt[64];
    unsigned n = 0;
    static const u8 ev[] = { 0x0E, 4, 1, 0x03, 0x0C, 0 };
    memcpy(s, ev, 3);
    n = 3;
    CHECK("pipe: half an event", ng_bthost_take(s, &n, NG_HCI_EVENT, pkt, sizeof pkt), 0);
    memcpy(s + n, ev + 3, 3);
    n += 3;
    memcpy(s + n, ev, 2);
    n += 2;
    CHECK("pipe: whole event", ng_bthost_take(s, &n, NG_HCI_EVENT, pkt, sizeof pkt), 7);
    CHECK("pipe: typed", pkt[0], NG_HCI_EVENT);
    CHECK("pipe: last byte", pkt[6], 0);
    CHECK("pipe: rest kept", n, 2);
    CHECK("pipe: next is short", ng_bthost_take(s, &n, NG_HCI_EVENT, pkt, sizeof pkt), 0);
}

/* A TCP stream of H4 packets, an ACL packet with a 16-bit length. */
static void test_stream(void)
{
    u8 s[600], pkt[600];
    unsigned n = 0;
    s[n++] = NG_HCI_ACL;
    s[n++] = 0x01;
    s[n++] = 0x20;
    s[n++] = 0x00;
    s[n++] = 0x01; /* 256 bytes */
    memset(s + n, 0x5A, 256);
    n += 256;
    s[n++] = NG_HCI_EVENT;
    CHECK("stream: ACL", ng_bthost_take(s, &n, 0, pkt, sizeof pkt), 5 + 256);
    CHECK("stream: ACL data", pkt[5 + 255], 0x5A);
    CHECK("stream: event header missing", ng_bthost_take(s, &n, 0, pkt, sizeof pkt), 0);
    s[0] = 9;
    n = 4;
    CHECK("stream: unknown type", ng_bthost_take(s, &n, 0, pkt, sizeof pkt), -1);
    CHECK("stream: dropped", n, 0);
}

static void test_names(void)
{
    char err[200];
    CHECK("off opens nothing", ng_bthost_open("off", err, (int)sizeof err) == NULL, 1);
    CHECK("off is no error", err[0], 0);
    CHECK("bad name", ng_bthost_open("bogus", err, (int)sizeof err) == NULL, 1);
    CHECK("bad name says why", err[0] != 0, 1);
    CHECK("bad tcp", ng_bthost_open("tcp:nohost", err, (int)sizeof err) == NULL, 1);
}

void test_bthost(int *checks, int *failures)
{
    g_checks = checks;
    g_failures = failures;
    test_pipe();
    test_stream();
    test_names();
}
