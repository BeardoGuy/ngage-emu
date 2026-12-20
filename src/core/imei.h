/* ngage-emu: the virtual phone's IMEI.
 *
 * An IMEI is 15 digits: an 8-digit type allocation code, a 6-digit serial
 * number and a check digit (Luhn, 3GPP TS 23.003 annex B). The machine holds
 * it; the phone reads it from the UEM and from its security record in flash
 * (see the UEM and the on-chip ROM in asic.c). */
#ifndef NG_IMEI_H
#define NG_IMEI_H

#define NG_IMEI_DIGITS 15

/* Default: all zeros, which has a valid check digit and is what test
 * equipment uses for "no IMEI". */
#define NG_IMEI_DEFAULT "000000000000000"

/* The Luhn check digit for the first 14 digits of s. */
int ng_imei_check_digit(const char *s);

/* Normalizes text to a 15-digit IMEI in out[16]: accepts 15 digits with a
 * correct check digit, or 14 digits (the check digit is added). Spaces,
 * dashes and slashes are ignored. Returns 1, or 0 with a reason in err. */
int ng_imei_parse(const char *text, char out[NG_IMEI_DIGITS + 1], char *err, int errlen);

/* The first 14 digits of an IMEI as the phone keeps them [ROM: ENOS
 * 0x514BFC0C reads them back]: the first digit in the high half of byte
 * 0, then two digits a byte, low half first, and 0xF in the high half of
 * byte 7 (ENOS 0x5164C274 checks it). The low half of byte 0 is not read;
 * it holds 0xA, the 3GPP TS 24.008 type of identity for an IMEI with the
 * odd/even bit set [HYP]. The phone works out the check digit itself. */
#define NG_IMEI_BCD_BYTES 8
void ng_imei_to_bcd(const char *imei, unsigned char out[NG_IMEI_BCD_BYTES]);

#endif
