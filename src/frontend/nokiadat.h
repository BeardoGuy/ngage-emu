/* ngage-emu: nokia.dat, the phone's own check of an N-Gage game card.
 *
 * A game card holds nokia.dat at its root: 20 bytes, the SHA-1 of
 *   CID byte 0 (MID), CID bytes 3-8 (PNM), K[CID byte 8 & 7Fh]
 * where K is a table of 128 9-byte keys in ENOS, each entry padded to 12
 * bytes (flash 0x313FB0 in V4.03; ENOS copies it to RAM 0x80009D68).
 * [ROM] When a program on the card starts, the loader (GD1ENG.DLL,
 * 0x50F31994) reads the CID through the MmcIf driver and nokia.dat, and
 * sends both to ENOS (sub-blocks 41h and 42h); ENOS builds the 16 bytes
 * above (0x515931D0) and hashes them (SHA-1, 0x516A7540). When the hash
 * is not nokia.dat, the phone shuts its applications down and restarts.
 * [run with the phone] Glimmerati's and Glimmerati v0.50's nokia.dat are
 * this hash of their real cards' CIDs, and the phone restarts for any
 * other manufacturer; the OEM ID, revision, serial and date are not part
 * of it.
 *
 * An ECP game's files give its card's product name (ecp.h), so the
 * manufacturer is what is left to find: one of 256. */
#ifndef NG_NOKIADAT_H
#define NG_NOKIADAT_H

#include "ng_types.h"

#include <stddef.h>

#define NG_NOKIADAT_SIZE 20

/* SHA-1 (FIPS 180-1) of n bytes. */
void ng_sha1(const u8 *data, size_t n, u8 out[20]);

/* Finds the manufacturer ID for which the CID's product name gives dat,
 * with the key table found in the flash image's first chip (ENOS).
 * Returns 1 with *mid, 0 if no manufacturer does, -1 if the flash has no
 * such table. */
int ng_nokiadat_mid(const u8 *flash, size_t size, const u8 dat[NG_NOKIADAT_SIZE], const u8 cid[16], u8 *mid);

#endif
