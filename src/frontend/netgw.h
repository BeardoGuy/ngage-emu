/* ngage-emu: a gateway from the phone's data connection to the host's
 * network, through SDL3_net.
 *
 * The simulated cell hands over the phone's IP packets (core/gprs.h). The
 * gateway ends the phone's TCP connections itself and opens a stream of the
 * host's for each, has a datagram socket for each UDP port the phone sends
 * from, and answers its name lookups with the host's. To the outside the
 * phone is this program: nothing can connect to it.
 *
 *   10.0.2.15  the phone
 *   10.0.2.2   this computer (127.0.0.1)
 *   10.0.2.3   the name server
 *
 * SDL3_net has no raw sockets, so ICMP goes no further than the gateway:
 * it answers a ping to 10.0.2.2 and 10.0.2.3 only. */
#ifndef NG_NETGW_H
#define NG_NETGW_H

#include "ng_types.h"

typedef struct NgNetGw NgNetGw;

/* Gives the phone an IP packet. Returns 1 when taken, 0 when there is no
 * room now, -1 when the phone has no connection. */
typedef int NgNetGwOut(void *ctx, const u8 *pkt, u32 n);

/* Returns NULL with a reason in err. */
NgNetGw *ng_netgw_open(NgNetGwOut *out, void *ctx, char *err, int errlen);
void ng_netgw_close(NgNetGw *g);

/* An IP packet from the phone; g is an NgNetGw (an NgGprsIpSend). */
void ng_netgw_packet(void *g, const u8 *pkt, u32 n);

/* Moves data between the two sides. To be called often, on the thread that
 * runs the phone; cycles and hz are its CPU's, for time-outs in its time. */
void ng_netgw_poll(NgNetGw *g, u64 cycles, u32 hz);

#endif
