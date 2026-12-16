#include "adsp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The version string, UTF-16 big-endian: "ENOS<x>-ADSP<y>-HH<z>" [IMG]. */
static int find_version(const u8 *file, size_t size, char *out, size_t cap)
{
    static const char tag[] = "ENOS";
    size_t i, k, n;
    for (i = 0; i + 2 * (sizeof tag - 1) <= size; i += 2) {
        for (k = 0; k < sizeof tag - 1; k++) {
            if (file[i + 2 * k] != 0 || file[i + 2 * k + 1] != (u8)tag[k]) {
                break;
            }
        }
        if (k < sizeof tag - 1) {
            continue;
        }
        for (n = 0; n + 1 < cap && i + 2 * n + 1 < size; n++) {
            u8 hi = file[i + 2 * n], lo = file[i + 2 * n + 1];
            if (hi != 0 || lo <= 0x20 || lo >= 0x7F) {
                break;
            }
            out[n] = (char)lo;
        }
        out[n] = 0;
        if (strstr(out, "-ADSP")) {
            return 1;
        }
    }
    return 0;
}

int ng_adsp_check(const u8 *file, size_t size, NgAdspInfo *info, char *err, int errlen)
{
    memset(info, 0, sizeof *info);
    if (size == 0 || size > NG_ADSP_FLASH_SIZE) {
        snprintf(err, (size_t)errlen, "%lu bytes do not fit the audio DSP's 16 Mbit flash",
                 (unsigned long)size);
        return 0;
    }
    if (!find_version(file, size, info->version, sizeof info->version)) {
        snprintf(err, (size_t)errlen, "no audio DSP version string (ENOS...-ADSP...) in it");
        return 0;
    }
    return 1;
}

int ng_adsp_load(NgAdsp *d, const u8 *file, size_t size)
{
    ng_adsp_free(d);
    d->flash = (u8 *)malloc(NG_ADSP_FLASH_SIZE);
    if (!d->flash) {
        return 0;
    }
    memset(d->flash, 0xFF, NG_ADSP_FLASH_SIZE);
    memcpy(d->flash, file, size < NG_ADSP_FLASH_SIZE ? size : NG_ADSP_FLASH_SIZE);
    return 1;
}

void ng_adsp_free(NgAdsp *d)
{
    free(d->flash);
    free(d->ram);
    d->flash = NULL;
    d->ram = NULL;
}

static u32 be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

/* ---- I/O space ---- */

static void discovered(NgAdsp *d, u16 port, int write)
{
    NgAdspDiscovery *x = d->discover;
    if (!x->first[port]) {
        x->first[port] = d->cpu.cycles + 1;
    }
    if (write) {
        x->writes[port]++;
    } else {
        x->reads[port]++;
    }
}

static int io_read(void *ctx, u16 port, u16 *v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    if (d->discover) {
        discovered(d, port, 0);
        *v = d->discover->value[port];
        return 1;
    }
    return 0;
}

static int io_write(void *ctx, u16 port, u16 v)
{
    NgAdsp *d = (NgAdsp *)ctx;
    if (d->discover) {
        discovered(d, port, 1);
        d->discover->value[port] = v;
        return 1;
    }
    return 0;
}

int ng_adsp_boot(NgAdsp *d, char *err, int errlen)
{
    u32 at = NG_ADSP_TABLE, vec = 0xFFFFFFFFu;
    if (!d->flash) {
        snprintf(err, (size_t)errlen, "no audio DSP image");
        return 0;
    }
    if (!d->ram) {
        d->ram = (u16 *)malloc(C55X_RAM_WORDS * sizeof *d->ram);
        if (!d->ram) {
            snprintf(err, (size_t)errlen, "out of memory");
            return 0;
        }
    }
    memset(d->ram, 0, C55X_RAM_WORDS * sizeof *d->ram); /* [HYP] RAM reads 0 */
    c55x_init(&d->cpu, d->ram, d->flash, NG_ADSP_FLASH_SIZE);
    d->cpu.io_read = io_read;
    d->cpu.io_write = io_write;
    d->cpu.io_ctx = d;
    for (;;) {
        u32 addr, count, k;
        if (at + 8 > NG_ADSP_FLASH_SIZE) {
            snprintf(err, (size_t)errlen, "the load table runs off the flash");
            return 0;
        }
        addr = be32(d->flash + at);
        count = be32(d->flash + at + 4);
        if (addr == 0xFFFFFFFFu) {
            break; /* erased flash ends it */
        }
        if (count > C55X_RAM_WORDS || addr + count > C55X_RAM_WORDS || addr < C55X_MMRS ||
            at + 8 + count * 2 > NG_ADSP_FLASH_SIZE) {
            snprintf(err, (size_t)errlen, "load table block at %X (%X words to %X) is not in RAM",
                     (unsigned)at, (unsigned)count, (unsigned)addr);
            return 0;
        }
        if (vec == 0xFFFFFFFFu) {
            vec = addr * 2; /* the first block: the vector table */
        }
        for (k = 0; k < count; k++) {
            const u8 *p = d->flash + at + 8 + k * 2;
            d->ram[addr + k] = (u16)((p[0] << 8) | p[1]);
        }
        at += 8 + count * 2;
    }
    if (vec == 0xFFFFFFFFu) {
        snprintf(err, (size_t)errlen, "the load table is empty");
        return 0;
    }
    if (!c55x_reset_to(&d->cpu, vec)) {
        snprintf(err, (size_t)errlen, "%s", d->cpu.why);
        return 0;
    }
    return 1;
}
