/* ngage-emu: Nokia service firmware files (the NEM-4 "MCU" file, e.g.
 * nem440.3c1, and its language pack, e.g. nem440.326) and the flash image
 * they make.
 *
 * Format [ROM]: worked out from the V4.03 files; every checksum below
 * holds for every block of both files.
 *   byte 0xA2, u32 header length (big-endian), then the header:
 *     u32 count, then count fields {u8 tag, u8 length, bytes}
 *     (0xC2 and 0xC3 are names, e.g. "WD2 BT2" / "STARSHIP & BT ALGORITHM")
 *   then blocks until the end of the file:
 *   0x25  the Bluetooth module's firmware (MCU file only), not contents of
 *         the phone's flash: 15-byte header with its total length (BE u32)
 *         at 6, then chunks {0x20, BE u32 length, u8 0xFF - sum of the
 *         length bytes, data}. [IMG] ARM code for the module's memory map
 *         (linked at 0x8000, RAM at 0x40000, registers at 0x60000), with
 *         the version text "V 4_06 28-09-00 LPRF (c) NMP." and the
 *         module's flash part (ST M28R400CB); see btcpu.c
 *   0x14  flash data: BE u32 physical address, u8 two's complement of the
 *         data's byte sum, BE u24 length, u8 0xFF - sum of bytes 1-8, data
 * The language pack is written after the MCU file and replaces some of
 * its blocks (the ROM header and directory gain the language files).
 * One area of the MCU file is coded; ng_fw_decode turns it plain.
 *
 * The flash image holds the three 8 MB chips at physical 0x00000000,
 * 0x02000000 and 0x04000000, the addresses the blocks are written to. */
#ifndef NG_NOKIAFW_H
#define NG_NOKIAFW_H

#include "ng_types.h"

#include <stddef.h>

#define NG_FLASH_CHIPS       3
#define NG_FLASH_CHIP_SIZE   0x00800000u /* 64 Mbit */
#define NG_FLASH_CHIP_STRIDE 0x02000000u /* chip-select spacing */
#define NG_FLASH_IMAGE_SIZE  (NG_FLASH_CHIPS * NG_FLASH_CHIP_SIZE)

typedef struct NgFwInfo
{
    char name[64];  /* the header's 0xC3 name */
    int has_loader; /* 1 for the MCU file (it carries a 0x25 block) */
    u32 bt_size;    /* bytes of the Bluetooth module's firmware in it */
    u32 blocks;     /* 0x14 blocks */
    u32 bytes;      /* flash bytes they hold */
} NgFwInfo;

/* Checks a firmware file without writing anything. Returns 1, or 0 with a
 * reason in err. */
int ng_fw_check(const u8 *file, size_t size, NgFwInfo *info, char *err, int errlen);

/* Writes the file's blocks into a flash image of NG_FLASH_IMAGE_SIZE bytes
 * (start it at 0xFF, erased). The file must have passed ng_fw_check. */
void ng_fw_apply(const u8 *file, size_t size, u8 *image);

/* The largest Bluetooth module firmware taken (its flash is 512 KB). */
#define NG_BT_FW_MAX 0x80000u

/* Copies the Bluetooth module's firmware (the 0x25 block) of a checked MCU
 * file into out (NG_BT_FW_MAX bytes). Returns its size, 0 for none. */
u32 ng_fw_bt_firmware(const u8 *file, size_t size, u8 *out);

/* Decodes the area of flash the MCU file holds coded (see nokiafw.c), after
 * all files are written. Returns 1 when it decoded, 0 when the ROM has no
 * coded area, or -1 with a reason in err for a key it does not know. */
int ng_fw_decode(u8 *image, char *err, int errlen);

/* Byte offset in the flash image of a physical address, or -1. */
long ng_flash_image_offset(u32 pa);

#endif
