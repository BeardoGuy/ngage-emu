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
    d->flash = NULL;
}
