/* ngage-emu: the host's serial ports, for a GSM modem behind a USB-serial
 * bridge (a SIM800C board has a CH340 in front of the module) or a modem
 * that is a USB serial device itself. 8 data bits, no parity, 1 stop bit,
 * no flow control. Windows (COMn), Linux (/dev/ttyUSBn, /dev/ttyACMn) and
 * macOS (/dev/cu.*). */
#ifndef NG_SERIAL_H
#define NG_SERIAL_H

#include "ng_types.h"

typedef struct NgSerial NgSerial;

/* Opens a port (e.g. COM5 or /dev/ttyUSB0) at baud. NULL on failure, with
 * the reason in err. */
NgSerial *ng_serial_open(const char *name, int baud, char *err, int errlen);
void ng_serial_close(NgSerial *s);

/* As NgAtLink's (atcmd.h): bytes written or read, 0 if nothing arrived in
 * timeout_ms, <0 if the port failed. */
int ng_serial_write(void *s, const void *buf, int n);
int ng_serial_read(void *s, void *buf, int cap, int timeout_ms);

typedef struct NgSerialPort
{
    char name[64];  /* to open it with */
    char desc[128]; /* what the system calls the device; may be empty */
    int usb;        /* on USB (Bluetooth and built-in ports are not) */
    u16 vid, pid;   /* its USB vendor and product, 0 if not known */
} NgSerialPort;

/* Lists up to max of the host's serial ports; returns how many. */
int ng_serial_list(NgSerialPort *out, int max);

#endif
