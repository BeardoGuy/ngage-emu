/* ngage-emu: the host's own Bluetooth controller, for the phone's
 * Bluetooth module (core/btmod.h) to pass HCI packets to.
 *
 * Where (the "bluetooth" setting):
 *   off            the module's stand-in (the default)
 *   usb            the first USB Bluetooth controller bound to WinUSB
 *                  (Windows; the controller is then the emulator's alone)
 *   usb:VVVV:PPPP  the one with this USB vendor and product id
 *   wsl            Windows: the PC's own controller, lent to the Linux in
 *                  WSL 2 while it is open (btwsl.h); wsl:BUSID for the one
 *                  at this usbipd bus id
 *   hciN           Linux: controller N through the HCI user channel (it
 *                  must be down, and the emulator needs CAP_NET_ADMIN)
 *   tcp:HOST:PORT  H4 packets over a TCP stream (a controller another
 *                  program serves, e.g. on another machine) */
#ifndef NG_BTHOST_H
#define NG_BTHOST_H

#include "btmod.h"

typedef struct NgBtHostLink NgBtHostLink;

/* Opens the controller named by where. Returns NULL with a reason in err;
 * for "off" returns NULL with err empty. */
NgBtHostLink *ng_bthost_open(const char *where, char *err, int errlen);
/* Whether where can be opened, without lending a controller to WSL to find
 * out; the reason in err if not, its name in name otherwise. */
int ng_bthost_check(const char *where, char *name, int namelen, char *err, int errlen);
void ng_bthost_close(NgBtHostLink *l);
/* The NgBtHost to attach to the module; valid until closed. */
const NgBtHost *ng_bthost(NgBtHostLink *l);

/* Writes the controllers this host can reach, one per line, into out.
 * Returns how many. */
int ng_bthost_list(char *out, int cap);
/* The same for Bluetooth controllers that are there but belong to another
 * driver, so that the phone cannot use them (Windows). */
int ng_bthost_held(char *out, int cap);

/* Takes the next whole H4 packet from a byte stream. s holds bytes not yet
 * taken (n of them), type is the packet type when the stream carries none
 * (a USB pipe), or 0 when each packet starts with its type byte. Returns
 * the packet's length (copied to pkt and removed from s), 0 when no whole
 * packet is there yet, or -1 when the stream cannot be read. */
int ng_bthost_take(u8 *s, unsigned *n, unsigned type, u8 *pkt, unsigned cap);

#endif
