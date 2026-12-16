/* The audio DSP's peripherals (C5509 I/O space): register reset values,
 * the PLL's lock, the timers and the strict refusals. */
#include "c5509.h"
#include "test.h"

#include <stdlib.h>

void test_c5509(void)
{
    NgC5509 *p = (NgC5509 *)malloc(sizeof *p);
    char why[160];
    u16 v = 0;
    if (!p) {
        CHECK_EQ("allocates", 0, 1);
        return;
    }
    c5509_reset(p);

    /* reset values from the data manual */
    CHECK_EQ("CLKMD reset", c5509_read(p, 0x1C00, 0, &v, why, sizeof why), C5509_OK);
    CHECK_EQ("CLKMD = 2002h", v, 0x2002);
    c5509_read(p, 0x1002, 0, &v, why, sizeof why);
    CHECK_EQ("TCR0 = 0010h (stopped)", v, 0x0010);
    c5509_read(p, 0x3C02, 0, &v, why, sizeof why);
    CHECK_EQ("I2CSTR = 0100h", v, 0x0100);
    c5509_read(p, 0x6C00, 0, &v, why, sizeof why);
    CHECK_EQ("EBSR = 0003h", v, 0x0003);
    CHECK_EQ("register name", c5509_name(0x0C01)[4], 'C'); /* DMA_CCR0 */
    CHECK_EQ("no register", c5509_read(p, 0x5000, 0, &v, why, sizeof why), C5509_NO_REGISTER);

    /* the PLL: x5 from 12 MHz, locked 100 us of the 12 MHz input later */
    CHECK_EQ("CLKMD write", c5509_write(p, 0x1C00, 0x0290, 100, why, sizeof why), C5509_OK);
    c5509_read(p, 0x1C00, 1299, &v, why, sizeof why);
    CHECK_EQ("locking: LOCK 0, BREAKLN kept", v, 0x0292);
    CHECK_EQ("bypass clock while locking", c5509_cpu_hz(p), 12000000u);
    c5509_read(p, 0x1C00, 1300, &v, why, sizeof why);
    CHECK_EQ("locked", v, 0x0293);
    CHECK_EQ("PLL clock", c5509_cpu_hz(p), 60000000u);

    /* timer 0: TDDR 1, PRD 9: TINT every 20 cycles, auto-reloaded */
    c5509_write(p, 0x1003, 0x0001, 0, why, sizeof why);
    c5509_write(p, 0x1001, 9, 0, why, sizeof why);
    c5509_write(p, 0x1002, 0x0430, 0, why, sizeof why); /* TLB, ARB, stopped */
    c5509_read(p, 0x1000, 0, &v, why, sizeof why);
    CHECK_EQ("TLB loads TIM", v, 9);
    CHECK_EQ("start", c5509_write(p, 0x1002, 0x0020, 0, why, sizeof why), C5509_OK);
    CHECK_EQ("first TINT in 20", c5509_sync(p, 0), 20);
    c5509_sync(p, 19);
    CHECK_EQ("no TINT yet", c5509_take_irqs(p), 0);
    c5509_sync(p, 20);
    CHECK_EQ("TINT0 is vector 4", c5509_take_irqs(p), 1u << 4);
    c5509_read(p, 0x1000, 23, &v, why, sizeof why);
    CHECK_EQ("TIM counts after the reload", v, 8);
    c5509_read(p, 0x1003, 23, &v, why, sizeof why);
    CHECK_EQ("PSC counts", (v >> 6) & 15, 0);
    CHECK_EQ("next TINT", c5509_sync(p, 23), 17);
    c5509_sync(p, 23 + 17 + 40);
    CHECK_EQ("several periods: one flag", c5509_take_irqs(p), 1u << 4);
    CHECK_EQ("TIM is read only", c5509_write(p, 0x1000, 3, 80, why, sizeof why), C5509_OK);
    c5509_read(p, 0x1000, 80, &v, why, sizeof why);
    CHECK_EQ("TIM kept", v, 9);
    CHECK_EQ("timer without auto-reload refused", c5509_write(p, 0x2402, 0x0000, 80, why, sizeof why),
             C5509_UNMODELLED);

    /* DMA: a channel synchronized to an event waits; one without would run */
    CHECK_EQ("synchronized DMA channel", c5509_write(p, 0x0C01, 0x4BC5, 80, why, sizeof why),
             C5509_OK);
    CHECK_EQ("unsynchronized DMA refused", c5509_write(p, 0x0C21, 0x0080, 80, why, sizeof why),
             C5509_UNMODELLED);

    /* McBSP: the receiver waits for a clock; transmitter refused */
    CHECK_EQ("McBSP receiver", c5509_write(p, 0x2C05, 0x0001, 80, why, sizeof why), C5509_OK);
    CHECK_EQ("McBSP transmitter refused", c5509_write(p, 0x2C04, 0x0001, 80, why, sizeof why),
             C5509_UNMODELLED);

    /* peripherals not modelled yet */
    CHECK_EQ("RTC refused", c5509_read(p, 0x1800, 80, &v, why, sizeof why), C5509_UNMODELLED);
    CHECK_EQ("USB clock refused", c5509_write(p, 0x1E00, 0, 80, why, sizeof why), C5509_UNMODELLED);
    free(p);
}
