#include "fbusnet.h"
#include "log.h"

#include <SDL3_net/SDL_net.h>
#include <stdlib.h>
#include <string.h>

struct NgFbusNet
{
    NgAsic *asic;
    NET_Server *server;
    NET_StreamSocket *client;
    u8 out[4096]; /* from the phone, since the last poll */
    unsigned out_n;
    u8 in[512]; /* for the phone, not yet taken */
    unsigned in_n;
};

static void from_phone(void *ctx, u8 byte)
{
    NgFbusNet *n = (NgFbusNet *)ctx;
    if (n->out_n < sizeof n->out) {
        n->out[n->out_n++] = byte;
    }
}

NgFbusNet *ng_fbusnet_open(NgAsic *asic, int port)
{
    NgFbusNet *n;
    NET_Address *addr;
    if (!NET_Init()) {
        ng_log(NG_LOG_ERROR, "fbus: SDL_net: %s", SDL_GetError());
        return NULL;
    }
    n = (NgFbusNet *)calloc(1, sizeof *n);
    if (!n) {
        NET_Quit();
        return NULL;
    }
    addr = NET_ResolveHostname("127.0.0.1");
    if (addr && NET_WaitUntilResolved(addr, 2000) == NET_SUCCESS) {
        n->server = NET_CreateServer(addr, (Uint16)port, 0);
    }
    if (addr) {
        NET_UnrefAddress(addr);
    }
    if (!n->server) {
        ng_log(NG_LOG_ERROR, "fbus: cannot listen on 127.0.0.1:%d: %s", port, SDL_GetError());
        free(n);
        NET_Quit();
        return NULL;
    }
    n->asic = asic;
    asic->fbus_out_ctx = n;
    asic->fbus_out = from_phone;
    ng_log(NG_LOG_INFO, "fbus: the phone's service port is at 127.0.0.1:%d", port);
    return n;
}

void ng_fbusnet_close(NgFbusNet *n)
{
    if (!n) {
        return;
    }
    n->asic->fbus_out = NULL;
    n->asic->fbus_out_ctx = NULL;
    if (n->client) {
        NET_DestroyStreamSocket(n->client);
    }
    NET_DestroyServer(n->server);
    free(n);
    NET_Quit();
}

void ng_fbusnet_poll(NgFbusNet *n)
{
    int got = 0;
    if (!n->client) {
        NET_StreamSocket *c = NULL;
        if (NET_AcceptClient(n->server, &c) && c) {
            n->client = c;
            ng_log(NG_LOG_INFO, "fbus: a program is connected");
        }
    }
    if (!n->client) {
        n->out_n = 0; /* nobody listens, as on an open connector */
        return;
    }
    if (n->out_n) {
        if (!NET_WriteToStreamSocket(n->client, n->out, (int)n->out_n)) {
            got = -1;
        }
        n->out_n = 0;
    }
    if (got == 0 && n->in_n < sizeof n->in) {
        got = NET_ReadFromStreamSocket(n->client, n->in + n->in_n, (int)(sizeof n->in - n->in_n));
        if (got > 0) {
            n->in_n += (unsigned)got;
        }
    }
    if (n->in_n) {
        u32 k = ng_asic_fbus_put(n->asic, n->in, n->in_n);
        n->in_n -= k;
        memmove(n->in, n->in + k, n->in_n);
    }
    if (got < 0) {
        ng_log(NG_LOG_INFO, "fbus: the program is gone");
        NET_DestroyStreamSocket(n->client);
        n->client = NULL;
        n->in_n = 0;
    }
}
