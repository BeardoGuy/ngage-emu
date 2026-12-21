/* bthci: serves a Linux Bluetooth controller to the emulator over TCP.
 *
 *   bthci [-1] hciN [PORT]   (as root; the port is 9254 unless given)
 *
 * Linux drives the controller, and so loads the firmware the maker's chips
 * need, and hands it over whole through the HCI user channel. Each packet
 * is H4 (its type byte, then the HCI packet) on both sides, as the
 * emulator's `--bluetooth tcp:HOST:PORT` takes it. Only this machine can
 * connect (on Windows with WSL, that includes Windows), one at a time. With
 * -1 it ends after the first connection, or when none comes in a minute.
 *
 * Meant for Windows: usbipd hands the PC's own adapter to WSL, this runs
 * there, and the emulator runs on Windows. The emulator holds a copy of
 * this file and does all that for `--bluetooth wsl` (btwsl.c). */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PORT_DEFAULT 9254

/* From the kernel's Bluetooth headers, which need not be installed. */
#define BT_FAMILY    31
#define BT_PROTO_HCI 1
#define BT_USER      1 /* the user channel */
#define BT_HCI_DOWN  _IOW('H', 202, int)

struct hci_addr
{
    sa_family_t family;
    unsigned short dev;
    unsigned short channel;
};

/* The length of the packet at p, 0 when its header is not all there, or
 * -1 when it is none. */
static int packet_len(const unsigned char *p, int n)
{
    if (n < 1) {
        return 0;
    }
    switch (p[0]) {
    case 1: /* command */
        return n < 4 ? 0 : 4 + p[3];
    case 2: /* ACL data */
        return n < 5 ? 0 : 5 + (p[3] | p[4] << 8);
    case 3: /* SCO data */
        return n < 4 ? 0 : 4 + p[3];
    default:
        return -1;
    }
}

static int write_all(int fd, const unsigned char *p, int n)
{
    while (n > 0) {
        ssize_t k = write(fd, p, (size_t)n);
        if (k < 0 && errno == EINTR) {
            continue;
        }
        if (k <= 0) {
            return 0;
        }
        p += k;
        n -= (int)k;
    }
    return 1;
}

/* Takes the controller; the kernel starts it (and loads its firmware) in
 * bind. */
static int open_hci(int dev)
{
    struct hci_addr a;
    int tries, fd = socket(BT_FAMILY, SOCK_RAW | SOCK_CLOEXEC, BT_PROTO_HCI);
    if (fd < 0) {
        perror("bthci: no Bluetooth in this kernel (try: modprobe btusb)");
        return -1;
    }
    memset(&a, 0, sizeof a);
    a.family = BT_FAMILY;
    a.dev = (unsigned short)dev;
    a.channel = BT_USER;
    /* The user channel wants the controller down; it is busy while the
     * kernel still sets it up. */
    for (tries = 0; tries < 20; tries++) {
        ioctl(fd, BT_HCI_DOWN, dev);
        if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0) {
            return fd;
        }
        if (errno != EBUSY) {
            break;
        }
        usleep(500000);
    }
    fprintf(stderr, "bthci: cannot take hci%d: %s%s\n", dev, strerror(errno),
            errno == EPERM || errno == EACCES ? " (run it as root)" : "");
    close(fd);
    return -1;
}

/* Passes packets both ways until one side ends. */
static void serve(int tcp, int hci)
{
    unsigned char in[8192], pkt[2048];
    int have = 0;
    struct pollfd p[2] = { { tcp, POLLIN, 0 }, { hci, POLLIN, 0 } };
    for (;;) {
        ssize_t n;
        int len;
        if (poll(p, 2, -1) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        if (p[1].revents) {
            n = read(hci, pkt, sizeof pkt);
            if (n <= 0 && !(n < 0 && errno == EINTR)) {
                fprintf(stderr, "bthci: the controller has gone\n");
                return;
            }
            if (n > 0 && !write_all(tcp, pkt, (int)n)) {
                return;
            }
        }
        if (p[0].revents) {
            n = read(tcp, in + have, sizeof in - (size_t)have);
            if (n <= 0) {
                return;
            }
            have += (int)n;
            while ((len = packet_len(in, have)) > 0 && len <= have) {
                if (write(hci, in, (size_t)len) != len) {
                    fprintf(stderr, "bthci: the controller refused a packet: %s\n", strerror(errno));
                }
                have -= len;
                memmove(in, in + len, (size_t)have);
            }
            if (len < 0 || len > (int)sizeof in) {
                fprintf(stderr, "bthci: not an HCI packet, closing\n");
                return;
            }
        }
    }
}

int main(int argc, char **argv)
{
    struct sockaddr_in a;
    int dev, port, srv, one = 1, once = argc > 1 && !strcmp(argv[1], "-1");
    struct timeval minute = { 60, 0 };
    argc -= once;
    argv += once;
    port = argc == 3 ? atoi(argv[2]) : PORT_DEFAULT;
    if (argc < 2 || argc > 3 || sscanf(argv[1], "hci%d", &dev) != 1 || dev < 0 || port <= 0 || port > 65535) {
        fprintf(stderr, "usage: bthci [-1] hciN [PORT]\n");
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);
    srv = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (srv < 0 || bind(srv, (struct sockaddr *)&a, sizeof a) < 0 || listen(srv, 1) < 0) {
        perror("bthci: cannot listen");
        return 1;
    }
    if (once) {
        setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, &minute, sizeof minute); /* of accept */
    }
    for (;;) {
        int hci = open_hci(dev), tcp;
        if (hci < 0) {
            return 1;
        }
        printf("hci%d is ready: ngage-emu run --bluetooth tcp:127.0.0.1:%d\n", dev, port);
        fflush(stdout);
        tcp = accept(srv, NULL, NULL);
        if (tcp >= 0) {
            setsockopt(tcp, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            printf("the emulator is connected\n");
            fflush(stdout);
            serve(tcp, hci);
            close(tcp);
            printf("the emulator has gone\n");
        }
        close(hci); /* resets the controller for the next one */
        if (once) {
            return 0;
        }
    }
}
