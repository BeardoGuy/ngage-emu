/* ngage-emu: finding a GSM modem on the host's serial ports and asking it
 * for its identity, for the virtual phone to take on its IMEI.
 *
 * A modem is looked for only on USB serial ports from makers of GSM
 * modules or of the USB-serial bridges modem boards use (ng_modem_
 * candidate), so that start-up does not send AT commands to Bluetooth
 * links or other people's devices. A port can also be named outright. */
#ifndef NG_MODEM_H
#define NG_MODEM_H

#include "atcmd.h"
#include "serial.h"

/* Whether p is worth asking for a modem: on USB, and from a known vendor
 * (or, on macOS, where vendors are not read, by its driver's name). */
int ng_modem_candidate(const NgSerialPort *p);

/* Looks for a modem on the port: tries the usual rates (115200 first,
 * which an auto-bauding SIM800 picks up from the first "AT") until it
 * answers, then asks who it is. Returns 1 with info and the rate in baud;
 * 0 with the reason in err. */
int ng_modem_probe(const char *port, NgModemInfo *info, int *baud, char *err, int errlen);

/* Probes every candidate port in turn, logging what it tries. Returns 1
 * with the first modem that gave its IMEI, its port in port[cap] and its
 * rate in baud; 0 if none did. */
int ng_modem_find(NgModemInfo *info, char *port, int cap, int *baud);

#endif
