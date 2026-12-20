/* IMEI check digit and parsing (3GPP TS 23.003 annex B). */
#include "imei.h"
#include "test.h"

#include <string.h>

void test_imei(void)
{
    static const unsigned char bcd_want[NG_IMEI_BCD_BYTES] = { 0x4A, 0x09, 0x51, 0x24, 0x30, 0x32, 0x57, 0xF1 };
    unsigned char bcd[NG_IMEI_BCD_BYTES];
    char out[NG_IMEI_DIGITS + 1], err[96];
    /* worked example from TS 23.003: 49015420323751 -> check digit 8 */
    CHECK_EQ("check digit", ng_imei_check_digit("49015420323751"), 8);
    CHECK_EQ("14 digits accepted", ng_imei_parse("49015420323751", out, err, sizeof err), 1);
    CHECK_EQ("check digit appended", !strcmp(out, "490154203237518"), 1);
    CHECK_EQ("15 digits, spaces", ng_imei_parse("49-015420-323751-8", out, err, sizeof err), 1);
    CHECK_EQ("wrong check digit", ng_imei_parse("490154203237517", out, err, sizeof err), 0);
    CHECK_EQ("too short", ng_imei_parse("1234", out, err, sizeof err), 0);
    CHECK_EQ("letters", ng_imei_parse("49015420323751X", out, err, sizeof err), 0);
    CHECK_EQ("default is valid", ng_imei_parse(NG_IMEI_DEFAULT, out, err, sizeof err), 1);
    ng_imei_to_bcd("490154203237518", bcd);
    CHECK_EQ("BCD as the phone keeps it", !memcmp(bcd, bcd_want, sizeof bcd), 1);
}
