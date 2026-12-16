/* ngage-emu: the audio DSP ("ADSP"), a TI TMS320DA250 (C55x core) with a
 * flash of its own.
 *
 * [manual] The NEM-4 service manual: TMS320DA250 for MP3/AAC, USB and MMC,
 * its own 16 Mbit flash, 12 MHz clock.
 * [IMG] The 4.03 image (E403A400H450.USB in the Phoenix data package, the
 * package's AdspFile) is that flash's contents: 1.4 MB; its flash driver
 * names Intel GT28F160B3T and ST M28W160BT/CT (16 Mbit, 16-bit, top boot);
 * code at byte 0x1000 starts with a C55x-style interrupt vector table;
 * strings are UTF-16 big-endian (C55x words); it carries its version as
 * "ENOS4.00-ADSP4.00-HH4.50" and TI's CSL 1.05 (Nov 2001).
 * [HYP] The file is the flash from offset 0 on; the rest reads erased.
 *
 * Not emulated yet: the DSP core. asic.c plays the DSP's side towards the
 * MCU. */
#ifndef NG_ADSP_H
#define NG_ADSP_H

#include "ng_types.h"

#include <stddef.h>

#define NG_ADSP_FLASH_SIZE 0x00200000u /* 16 Mbit */

typedef struct NgAdspInfo
{
    char version[64]; /* e.g. "ENOS4.00-ADSP4.00-HH4.50" */
} NgAdspInfo;

typedef struct NgAdsp
{
    u8 *flash; /* NG_ADSP_FLASH_SIZE bytes, NULL without an image */
} NgAdsp;

/* Checks that a file is an ADSP flash image. Returns 1, or 0 with a
 * reason in err. */
int ng_adsp_check(const u8 *file, size_t size, NgAdspInfo *info, char *err, int errlen);

/* Gives the ADSP its flash contents (a file that passed ng_adsp_check).
 * Returns 0 when out of memory. */
int ng_adsp_load(NgAdsp *d, const u8 *file, size_t size);
void ng_adsp_free(NgAdsp *d);

#endif
