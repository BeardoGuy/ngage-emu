/* ngage-emu: the phone's FBUS service port as a TCP server, with SDL3_net.
 * Carries the bytes on the line both ways, as the Twister box's serial port
 * does once the phone is on (docs/FLASHING.md 12.4). Listens on the loopback
 * address only; one client at a time. Everything runs on the emulation
 * thread, between slices. */
#ifndef NG_FBUSNET_H
#define NG_FBUSNET_H

#include "asic.h"

#define NG_FBUS_DEFAULT_PORT 2346

typedef struct NgFbusNet NgFbusNet;

/* Returns NULL, with the reason logged, when it cannot listen. */
NgFbusNet *ng_fbusnet_open(NgAsic *asic, int port);
void ng_fbusnet_close(NgFbusNet *n);
/* Accepts a client and moves what has arrived; call between slices. */
void ng_fbusnet_poll(NgFbusNet *n);

#endif
