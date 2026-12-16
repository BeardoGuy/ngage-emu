/* ngage-emu: NOR flash chip (AMD Am29BDS643G command interface).
 *
 * The NEM-4 carries three AMD Am29N643GT70MVAI parts (marking "N643G7MI"),
 * the multiplexed-bus member of the Am29BDS643G family:
 * 64 Mbit, 4M x 16, 1.8 V, burst, multiplexed address/data bus. The
 * array is read directly; writes go to the chip's command state machine.
 * Only the commands seen so far are modelled; any other command stops
 * the machine in strict mode. */
#ifndef NG_FLASH_H
#define NG_FLASH_H

#include "bus.h"

typedef struct NgFlash {
    NgBus *bus;
    const char *name;
    u32 base;               /* physical address of the part */
    const u8 *array;        /* initial contents (little-endian 16-bit words) */
    u8 *ram;                /* writable overlay, allocated on first program/erase */
    u32 size;               /* bytes of array present */
    int cycle;              /* position in a command sequence */
    int autoselect;         /* 1 while in autoselect (ID) mode */
    u32 config;             /* burst configuration register (A12-A19) */
    int status;             /* 1 while reads return the Intel ready status */
    int lock_setup;         /* 1 after an Intel 0x60 lock/config setup */
} NgFlash;

/* Maps the part at `base` with room for 8 MB; `array` may be shorter (the
 * rest reads as erased, 0xFFFF). */
void ng_flash_map(NgFlash *f, NgBus *bus, const char *name, u32 base,
                  const u8 *array, u32 size, int cost_n, int cost_s);
void ng_flash_reset(NgFlash *f);
/* Frees the writable overlay, if any. */
void ng_flash_free(NgFlash *f);

#endif
