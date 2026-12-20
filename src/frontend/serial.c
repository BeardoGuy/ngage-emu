/* ngage-emu: the host's serial ports (see serial.h). */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE /* realpath, and termios' higher rates */
#endif
#include "serial.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "VID_1A86" and "PID_7523" in a Windows hardware ID ("USB\VID_1A86&PID_
 * 7523&REV_0264", "FTDIBUS\VID_0403+PID_6001+..."), or the hex in a Linux
 * idVendor file. */
static u16 hex16(const char *s)
{
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                       : -1;
        if (d < 0) {
            return 0;
        }
        v = v << 4 | (unsigned)d;
    }
    return (u16)v;
}

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
/* After windows.h, which it needs. */
#include <setupapi.h>

struct NgSerial
{
    HANDLE h;
    int timeout; /* the read timeout set, -1 none yet */
};

NgSerial *ng_serial_open(const char *name, int baud, char *err, int errlen)
{
    char path[80];
    DCB dcb;
    COMMTIMEOUTS to;
    NgSerial *s;
    HANDLE h;

    snprintf(path, sizeof path, "\\\\.\\%s", name);
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        snprintf(err, (size_t)errlen, "%s: %s", name,
                 e == ERROR_FILE_NOT_FOUND  ? "no such port"
                 : e == ERROR_ACCESS_DENIED ? "in use by another program"
                 : e == ERROR_SEM_TIMEOUT   ? "the device does not answer"
                                            : "cannot be opened");
        return NULL;
    }
    memset(&dcb, 0, sizeof dcb);
    dcb.DCBlength = sizeof dcb;
    if (!GetCommState(h, &dcb)) {
        snprintf(err, (size_t)errlen, "%s: not a serial port", name);
        CloseHandle(h);
        return NULL;
    }
    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(h, &dcb)) {
        snprintf(err, (size_t)errlen, "%s: cannot set %d baud", name, baud);
        CloseHandle(h);
        return NULL;
    }
    memset(&to, 0, sizeof to);
    to.ReadIntervalTimeout = MAXDWORD;
    to.WriteTotalTimeoutConstant = 1000;
    SetCommTimeouts(h, &to);
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR | PURGE_RXABORT | PURGE_TXABORT);
    s = (NgSerial *)calloc(1, sizeof *s);
    if (!s) {
        CloseHandle(h);
        snprintf(err, (size_t)errlen, "out of memory");
        return NULL;
    }
    s->h = h;
    s->timeout = 0;
    return s;
}

void ng_serial_close(NgSerial *s)
{
    if (s) {
        CloseHandle(s->h);
        free(s);
    }
}

int ng_serial_write(void *p, const void *buf, int n)
{
    NgSerial *s = (NgSerial *)p;
    DWORD done = 0;
    if (!WriteFile(s->h, buf, (DWORD)n, &done, NULL)) {
        return -1;
    }
    return (int)done;
}

int ng_serial_read(void *p, void *buf, int cap, int timeout_ms)
{
    NgSerial *s = (NgSerial *)p;
    DWORD done = 0;
    if (timeout_ms != s->timeout) {
        COMMTIMEOUTS to;
        memset(&to, 0, sizeof to);
        /* With a total timeout: return as soon as a byte has arrived, or
         * after timeout_ms. Without: return what is there. */
        to.ReadIntervalTimeout = MAXDWORD;
        to.ReadTotalTimeoutMultiplier = timeout_ms > 0 ? MAXDWORD : 0;
        to.ReadTotalTimeoutConstant = timeout_ms > 0 ? (DWORD)timeout_ms : 0;
        to.WriteTotalTimeoutConstant = 1000;
        if (!SetCommTimeouts(s->h, &to)) {
            return -1;
        }
        s->timeout = timeout_ms;
    }
    if (!ReadFile(s->h, buf, (DWORD)cap, &done, NULL)) {
        return -1;
    }
    return (int)done;
}

/* The ports and modems device classes: a USB-serial bridge's port is in
 * the first, a modem that is a USB device itself often in the second
 * (with the port it is "AttachedTo"). */
static const GUID port_classes[] = {
    { 0x4D36E978, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } },
    { 0x4D36E96D, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } },
};

static int reg_string(HKEY key, const char *value, char *out, DWORD cap)
{
    DWORD type = 0, size = cap - 1;
    if (RegQueryValueExA(key, value, NULL, &type, (BYTE *)out, &size) != ERROR_SUCCESS || type != REG_SZ) {
        return 0;
    }
    out[size] = 0;
    return out[0] != 0;
}

int ng_serial_list(NgSerialPort *out, int max)
{
    int n = 0, c, k;
    for (c = 0; c < (int)(sizeof port_classes / sizeof port_classes[0]); c++) {
        HDEVINFO set = SetupDiGetClassDevsA(&port_classes[c], NULL, NULL, DIGCF_PRESENT);
        SP_DEVINFO_DATA dev;
        DWORD i;
        if (set == INVALID_HANDLE_VALUE) {
            continue;
        }
        for (i = 0; n < max; i++) {
            char name[64], hwid[512];
            const char *v, *pp;
            NgSerialPort *p = &out[n];
            HKEY key;
            int dup = 0;
            dev.cbSize = sizeof dev;
            if (!SetupDiEnumDeviceInfo(set, i, &dev)) {
                break;
            }
            key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (key == INVALID_HANDLE_VALUE) {
                continue;
            }
            name[0] = 0;
            if (!reg_string(key, "PortName", name, sizeof name)) {
                reg_string(key, "AttachedTo", name, sizeof name);
            }
            RegCloseKey(key);
            if (strncmp(name, "COM", 3) != 0) {
                continue; /* a printer port, or a modem without a port */
            }
            for (k = 0; k < n; k++) {
                dup |= !strcmp(out[k].name, name);
            }
            if (dup) {
                continue;
            }
            memset(p, 0, sizeof *p);
            snprintf(p->name, sizeof p->name, "%s", name);
            if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_FRIENDLYNAME, NULL, (BYTE *)p->desc,
                                                   sizeof p->desc - 1, NULL)) {
                p->desc[0] = 0;
            }
            hwid[0] = 0;
            if (SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_HARDWAREID, NULL, (BYTE *)hwid,
                                                  sizeof hwid - 2, NULL)) {
                hwid[sizeof hwid - 2] = 0;
                hwid[sizeof hwid - 1] = 0;
                p->usb = !strncmp(hwid, "USB\\", 4) || !strncmp(hwid, "FTDIBUS\\", 8) ||
                         !strncmp(hwid, "USBSER", 6);
                if (p->usb && (v = strstr(hwid, "VID_")) && (pp = strstr(hwid, "PID_"))) {
                    p->vid = hex16(v + 4);
                    p->pid = hex16(pp + 4);
                }
            }
            n++;
        }
        SetupDiDestroyDeviceInfoList(set);
    }
    return n;
}

#else /* POSIX */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

struct NgSerial
{
    int fd;
};

static speed_t baud_constant(int baud)
{
    switch (baud) {
    case 1200:
        return B1200;
    case 2400:
        return B2400;
    case 4800:
        return B4800;
    case 9600:
        return B9600;
    case 19200:
        return B19200;
    case 38400:
        return B38400;
#ifdef B57600
    case 57600:
        return B57600;
#endif
#ifdef B115200
    case 115200:
        return B115200;
#endif
#ifdef B230400
    case 230400:
        return B230400;
#endif
#ifdef B460800
    case 460800:
        return B460800;
#endif
    default:
        return 0;
    }
}

NgSerial *ng_serial_open(const char *name, int baud, char *err, int errlen)
{
    struct termios t;
    speed_t sp = baud_constant(baud);
    NgSerial *s;
    int fd;

    if (!sp) {
        snprintf(err, (size_t)errlen, "%s: %d baud is not supported", name, baud);
        return NULL;
    }
    fd = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        snprintf(err, (size_t)errlen, "%s: %s", name, strerror(errno));
        return NULL;
    }
    if (tcgetattr(fd, &t) != 0) {
        snprintf(err, (size_t)errlen, "%s: not a serial port", name);
        close(fd);
        return NULL;
    }
    /* Raw: no line editing, no character translation, no flow control. */
    t.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IXOFF | IXANY);
    t.c_oflag &= ~(tcflag_t)OPOST;
    t.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t.c_cflag &= ~(tcflag_t)(CSIZE | PARENB | CSTOPB);
#ifdef CRTSCTS
    t.c_cflag &= ~(tcflag_t)CRTSCTS;
#endif
    t.c_cflag |= CS8 | CREAD | CLOCAL;
    t.c_cc[VMIN] = 0;
    t.c_cc[VTIME] = 0;
    if (cfsetispeed(&t, sp) != 0 || cfsetospeed(&t, sp) != 0 || tcsetattr(fd, TCSANOW, &t) != 0) {
        snprintf(err, (size_t)errlen, "%s: cannot set %d baud", name, baud);
        close(fd);
        return NULL;
    }
    tcflush(fd, TCIOFLUSH);
    s = (NgSerial *)calloc(1, sizeof *s);
    if (!s) {
        close(fd);
        snprintf(err, (size_t)errlen, "out of memory");
        return NULL;
    }
    s->fd = fd;
    return s;
}

void ng_serial_close(NgSerial *s)
{
    if (s) {
        close(s->fd);
        free(s);
    }
}

int ng_serial_write(void *p, const void *buf, int n)
{
    NgSerial *s = (NgSerial *)p;
    const char *b = (const char *)buf;
    int done = 0;
    while (done < n) {
        struct pollfd pf;
        ssize_t w = write(s->fd, b + done, (size_t)(n - done));
        if (w > 0) {
            done += (int)w;
            continue;
        }
        if (w < 0 && errno != EAGAIN && errno != EINTR) {
            return -1;
        }
        pf.fd = s->fd;
        pf.events = POLLOUT;
        pf.revents = 0;
        if (poll(&pf, 1, 1000) <= 0) {
            return done;
        }
    }
    return done;
}

int ng_serial_read(void *p, void *buf, int cap, int timeout_ms)
{
    NgSerial *s = (NgSerial *)p;
    struct pollfd pf;
    ssize_t r;
    int ready;
    pf.fd = s->fd;
    pf.events = POLLIN;
    pf.revents = 0;
    ready = poll(&pf, 1, timeout_ms);
    if (ready < 0) {
        return errno == EINTR ? 0 : -1;
    }
    if (!ready) {
        return 0;
    }
    r = read(s->fd, buf, (size_t)cap);
    if (r < 0) {
        return errno == EAGAIN || errno == EINTR ? 0 : -1;
    }
    if (!r && (pf.revents & (POLLHUP | POLLERR))) {
        return -1; /* unplugged */
    }
    return (int)r;
}

/* A Linux tty's USB vendor and product: the idVendor and idProduct of the
 * USB device above it in sysfs. */
static void linux_usb_ids(NgSerialPort *p, const char *tty)
{
    char path[PATH_MAX], real[PATH_MAX], file[PATH_MAX + 16], text[8];
    int depth;
    snprintf(path, sizeof path, "/sys/class/tty/%s/device", tty);
    if (!realpath(path, real)) {
        return;
    }
    for (depth = 0; depth < 4; depth++) {
        FILE *f;
        char *slash;
        snprintf(file, sizeof file, "%s/idVendor", real);
        if ((f = fopen(file, "r")) != NULL) {
            if (fgets(text, sizeof text, f)) {
                p->vid = hex16(text);
            }
            fclose(f);
            snprintf(file, sizeof file, "%s/idProduct", real);
            if ((f = fopen(file, "r")) != NULL) {
                if (fgets(text, sizeof text, f)) {
                    p->pid = hex16(text);
                }
                fclose(f);
            }
            snprintf(file, sizeof file, "%s/product", real);
            if ((f = fopen(file, "r")) != NULL) {
                if (fgets(p->desc, sizeof p->desc, f)) {
                    p->desc[strcspn(p->desc, "\r\n")] = 0;
                }
                fclose(f);
            }
            return;
        }
        slash = strrchr(real, '/');
        if (!slash || slash == real) {
            return;
        }
        *slash = 0;
    }
}

int ng_serial_list(NgSerialPort *out, int max)
{
    /* USB serial devices by their names: Linux's USB-serial and CDC ACM
     * drivers, and macOS's call-out devices of the usual bridge drivers. */
    static const char *const prefixes[] = { "ttyUSB", "ttyACM", "cu.usbserial", "cu.wchusbserial",
                                            "cu.SLAB_USBtoUART", "cu.usbmodem" };
    DIR *d = opendir("/dev");
    struct dirent *e;
    int n = 0;
    size_t k;
    if (!d) {
        return 0;
    }
    while (n < max && (e = readdir(d)) != NULL) {
        for (k = 0; k < sizeof prefixes / sizeof prefixes[0]; k++) {
            size_t len = strlen(e->d_name);
            if (!strncmp(e->d_name, prefixes[k], strlen(prefixes[k])) && len + 6 <= sizeof out[n].name) {
                NgSerialPort *p = &out[n++];
                memset(p, 0, sizeof *p);
                memcpy(p->name, "/dev/", 5);
                memcpy(p->name + 5, e->d_name, len + 1);
                p->usb = 1;
                if (k < 2) {
                    linux_usb_ids(p, e->d_name);
                }
                break;
            }
        }
    }
    closedir(d);
    return n;
}

#endif
