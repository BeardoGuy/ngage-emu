/* ngage-emu: lends the PC's own Bluetooth controller to the Linux in WSL 2
 * for one run (Windows only). usbipd-win hands the controller over, Linux
 * drives it (and loads the firmware its maker's chips need), and
 * tools/bthci.c, built there from the copy in the emulator, serves it as H4
 * packets on NG_BTWSL_PORT of this PC. */
#ifndef NG_BTWSL_H
#define NG_BTWSL_H

#define NG_BTWSL_PORT 9254

typedef struct NgBtWsl NgBtWsl;

/* A device in the output of "usbipd state". */
typedef struct NgUsbipdDevice
{
    char busid[32];
    char inst[256]; /* its Windows instance id */
    int shared;     /* it may be lent */
    int attached;   /* it is lent already */
} NgUsbipdDevice;

/* Picks a device from the JSON text of "usbipd state": the one at bus id
 * want, or, when want is empty, the first whose instance id is among ids
 * (one per line), else the first lent one that calls itself Bluetooth.
 * Returns 0 when there is none. */
int ng_btwsl_pick(const char *json, const char *want, const char *ids, NgUsbipdDevice *out);

/* Whether the controller at bus id busid (empty for the first one) can be
 * lent; the reason in err if not. Changes nothing. ids as above. */
int ng_btwsl_check(const char *busid, const char *ids, char *err, int errlen);

/* Lends the controller and waits until it is served. NULL with a reason in
 * err when that fails; Windows has the controller back then. */
NgBtWsl *ng_btwsl_start(const char *busid, const char *ids, char *err, int errlen);

/* Gives it back to Windows. Close the connection to the server first. The
 * same happens by itself when that connection ends without this. */
void ng_btwsl_stop(NgBtWsl *w);

#endif
