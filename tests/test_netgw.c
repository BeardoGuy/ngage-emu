/* The gateway from the phone's data connection to the host's network
 * (netgw.h), with servers of this program's own on 127.0.0.1. */
#include "netgw.h"

#include <SDL3/SDL.h>
#include <SDL3_net/SDL_net.h>

#include <stdio.h>
#include <string.h>

void test_netgw(int *checks, int *failures);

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

#define HZ      1000000u /* a cycle is a microsecond */
#define PHONE   0x0A00020Fu
#define GATEWAY 0x0A000202u
#define SERVER  0x0A000203u

#define FIN 0x01u
#define SYN 0x02u
#define RST 0x04u
#define ACK 0x10u

static NgNetGw *g_gw;
static u64 g_now;
static u8 g_rx[1500]; /* the gateway's last packet for the phone */
static u32 g_rxn;

static int to_phone(void *ctx, const u8 *pkt, u32 n)
{
    (void)ctx;
    if (g_rxn) {
        return 0;
    }
    memcpy(g_rx, pkt, n);
    g_rxn = n;
    return 1;
}

static void put16(u8 *p, u32 v)
{
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void put32(u8 *p, u32 v)
{
    put16(p, v >> 16);
    put16(p + 2, v);
}

static u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static u32 sum(u32 s, const u8 *p, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) {
        s += i & 1u ? p[i] : (u32)p[i] << 8;
    }
    while (s >> 16) {
        s = (s & 0xFFFFu) + (s >> 16);
    }
    return s;
}

/* An IP packet from the phone; at is where its checksum goes (0: none). */
static void from_phone(u32 dst, u32 proto, u8 *body, u32 n, u32 at)
{
    u8 p[1500] = { 0x45 };
    if (at) {
        body[at] = body[at + 1] = 0;
        u8 ph[12] = { 0 };
        put32(ph, PHONE);
        put32(ph + 4, dst);
        ph[9] = (u8)proto;
        put16(ph + 10, n);
        put16(body + at, ~sum(proto == 1 ? 0 : sum(0, ph, 12), body, n));
    }
    put16(p + 2, 20 + n);
    p[8] = 255;
    p[9] = (u8)proto;
    put32(p + 12, PHONE);
    put32(p + 16, dst);
    put16(p + 10, ~sum(0, p, 20));
    memcpy(p + 20, body, n);
    ng_netgw_packet(g_gw, p, 20 + n);
}

/* Waits for a packet for the phone, up to ms of the host's time. */
static int answer(u32 ms)
{
    Uint64 end = SDL_GetTicks() + ms;
    g_rxn = 0;
    while (!g_rxn) {
        ng_netgw_poll(g_gw, g_now, HZ);
        if (!g_rxn && SDL_GetTicks() >= end) {
            return 0;
        }
        SDL_Delay(1);
    }
    CHECK("packet for the phone: header", sum(0, g_rx, 20), 0xFFFF);
    CHECK("packet for the phone: address", get32(g_rx + 16) == PHONE, 1);
    return 1;
}

static void segment(u32 port, u32 seq, u32 ack, u32 flags, const char *data)
{
    u8 s[200] = { 0 };
    u32 n = (u32)strlen(data);
    put16(s, 1024);
    put16(s + 2, port);
    put32(s + 4, seq);
    put32(s + 8, ack);
    s[12] = 0x50;
    s[13] = (u8)flags;
    put16(s + 14, 4096);
    memcpy(s + 20, data, n);
    from_phone(GATEWAY, 6, s, 20 + n, 16);
}

static NET_Address *loopback(void)
{
    NET_Address *a = NET_ResolveHostname("127.0.0.1");
    if (a) {
        NET_WaitUntilResolved(a, 5000);
    }
    return a;
}

static void test_tcp(NET_Address *lo)
{
    NET_Server *srv = NULL;
    NET_StreamSocket *s = NULL;
    u32 port, seq = 0xFFFFFFF0u, iss;
    char buf[64] = { 0 };
    int i, n = 0;
    for (port = 47100; port < 47200 && !srv; port++) {
        srv = NET_CreateServer(lo, (Uint16)port, 0);
    }
    port--;
    CHECK("tcp: test server", srv != NULL, 1);
    if (!srv) {
        return;
    }
    segment(port, seq, 0, SYN, "");
    CHECK("tcp: SYN answered", answer(5000), 1);
    CHECK("tcp: with SYN and ACK", g_rx[33], SYN | ACK);
    CHECK("tcp: acknowledging it", get32(g_rx + 28) == seq + 1u, 1);
    CHECK("tcp: from the port", (u32)g_rx[20] << 8 | g_rx[21], port);
    iss = get32(g_rx + 24) + 1u;
    seq++;
    for (i = 0; i < 1000 && !s; i++) {
        NET_AcceptClient(srv, &s);
        SDL_Delay(1);
    }
    CHECK("tcp: the server has it", s != NULL, 1);
    if (!s) {
        NET_DestroyServer(srv);
        return;
    }
    segment(port, seq, iss, ACK, "0123456789ABCDEFGHIJ"); /* over the sequence number's wrap */
    seq += 20;
    CHECK("tcp: data acknowledged", answer(5000) && g_rx[33] == ACK && get32(g_rx + 28) == seq, 1);
    for (i = 0; i < 1000 && n < 20; i++) {
        int k = NET_ReadFromStreamSocket(s, buf + n, 20 - n);
        n += k > 0 ? k : 0;
        SDL_Delay(1);
    }
    CHECK("tcp: data at the server", n == 20 && !memcmp(buf, "0123456789ABCDEFGHIJ", 20), 1);
    segment(port, seq - 20u, iss, ACK, "0123456789ABCDEFGHIJ");
    CHECK("tcp: data again acknowledged", answer(5000) && get32(g_rx + 28) == seq, 1);
    CHECK("tcp: but not passed on", NET_ReadFromStreamSocket(s, buf, 20), 0);

    NET_WriteToStreamSocket(s, "answer", 6);
    CHECK("tcp: data for the phone", answer(5000) && g_rxn == 46 && !memcmp(g_rx + 40, "answer", 6), 1);
    CHECK("tcp: in sequence", get32(g_rx + 24) == iss, 1);
    CHECK("tcp: not sent twice at once", answer(50), 0);
    g_now += 11u * HZ;
    CHECK("tcp: sent again after a time", answer(5000) && g_rxn == 46 && get32(g_rx + 24) == iss, 1);
    iss += 6;
    segment(port, seq, iss, ACK, "");

    NET_DestroyStreamSocket(s);
    CHECK("tcp: the server closes", answer(5000) && (g_rx[33] & FIN) && get32(g_rx + 24) == iss, 1);
    iss++;
    segment(port, seq, iss, ACK | FIN, "");
    CHECK("tcp: the phone too", answer(5000) && get32(g_rx + 28) == seq + 1u, 1);
    segment(port, seq + 1u, iss, ACK, "x");
    CHECK("tcp: nothing left of it", answer(5000) && (g_rx[33] & RST), 1);

    /* Nothing listens there now. */
    NET_DestroyServer(srv);
    segment(port, 100, 0, SYN, "");
    CHECK("tcp: refused", answer(20000) && (g_rx[33] & RST) && get32(g_rx + 28) == 101u, 1);
}

static void test_udp(NET_Address *lo)
{
    NET_DatagramSocket *s = NULL;
    NET_Datagram *d = NULL;
    u8 b[60] = { 0 };
    static u8 big[3000];
    u32 port;
    int i;
    for (port = 47200; port < 47300 && !s; port++) {
        s = NET_CreateDatagramSocket(lo, (Uint16)port, 0);
    }
    port--;
    CHECK("udp: test socket", s != NULL, 1);
    if (!s) {
        return;
    }
    put16(b, 1025);
    put16(b + 2, port);
    put16(b + 4, 12);
    memcpy(b + 8, "ping", 4);
    from_phone(GATEWAY, 17, b, 12, 6);
    for (i = 0; i < 2000 && !d; i++) {
        NET_ReceiveDatagram(s, &d);
        SDL_Delay(1);
    }
    CHECK("udp: at the server", d && d->buflen == 4 && !memcmp(d->buf, "ping", 4), 1);
    if (d) {
        NET_SendDatagram(s, d->addr, d->port, "pong", 4);
        CHECK("udp: the answer", answer(5000) && g_rxn == 32 && !memcmp(g_rx + 28, "pong", 4), 1);
        CHECK("udp: from the server's address", get32(g_rx + 12) == GATEWAY, 1);
        CHECK("udp: to the phone's port", (u32)g_rx[22] << 8 | g_rx[23], 1025);
        NET_SendDatagram(s, d->addr, d->port, big, sizeof big);
        CHECK("udp: a long one", answer(5000) && g_rxn == 1500 && g_rx[6] == 0x20, 1);
        CHECK("udp: in three parts", answer(5000) && answer(5000) && g_rxn == 20 + 3008 - 2 * 1480 && !(g_rx[6] & 0x20),
              1);
        NET_DestroyDatagram(d);
    }
    NET_DestroyDatagramSocket(s);

    from_phone(0x7F000001u, 17, b, 12, 6);
    CHECK("udp: the host's loopback by number", answer(1000) && g_rx[9] == 1 && g_rx[20] == 3, 1);
}

static void test_dns(void)
{
    static const u8 q[] = { 0, 0, 0, 53, 0, 0, 0, 0, 0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0,
                            0, 9, 'l', 'o', 'c', 'a', 'l', 'h', 'o', 's', 't', 0, 0, 1, 0, 1 };
    u8 b[sizeof q];
    memcpy(b, q, sizeof q);
    put16(b, 1026);
    put16(b + 4, sizeof q);
    from_phone(SERVER, 17, b, sizeof q, 6);
    CHECK("dns: answered", answer(10000), 1);
    CHECK("dns: the query's id", g_rx[28] == 0x12 && g_rx[29] == 0x34, 1);
    CHECK("dns: no error, one address or more", (g_rx[31] & 15) == 0 && g_rx[35] >= 1, 1);
    CHECK("dns: localhost", get32(g_rx + 20 + sizeof q + 12) == 0x7F000001u, 1);
    b[sizeof q - 3] = 28; /* AAAA */
    from_phone(SERVER, 17, b, sizeof q, 6);
    CHECK("dns: no IPv6 addresses", answer(1000) && (g_rx[31] & 15) == 0 && g_rx[35] == 0, 1);
}

void test_netgw(int *checks, int *failures)
{
    char err[200] = "";
    u8 echo[12] = { 8, 0, 0, 0, 1, 2, 3, 4, 'a', 'b', 'c', 'd' };
    NET_Address *lo;
    g_checks = checks;
    g_failures = failures;
    g_gw = ng_netgw_open(to_phone, NULL, err, (int)sizeof err);
    CHECK("gateway", g_gw != NULL, 1);
    if (!g_gw) {
        return;
    }
    from_phone(GATEWAY, 1, echo, sizeof echo, 2);
    CHECK("ping", answer(1000) && g_rx[20] == 0 && !memcmp(g_rx + 24, echo + 4, 8), 1);
    lo = loopback();
    CHECK("loopback address", lo != NULL, 1);
    if (lo) {
        test_tcp(lo);
        test_udp(lo);
        NET_UnrefAddress(lo);
    }
    test_dns();
    ng_netgw_close(g_gw);
}
