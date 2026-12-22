/* ngbox: USB side on a Raspberry Pi Pico. One USB serial port (CDC) that
 * ngflash opens with --backend pico. Box commands go to box.c; in
 * pass-through the bytes go straight between the PC and the phone's FBUS.
 * The PC's serial settings stand in for the FTDI ones the real box has:
 * DTR (ends pass-through) and the baud rate (the FBUS rate in
 * pass-through). */
#include "box.h"
#include "link_pico.h"

#include "bsp/board_api.h"
#include "pico/stdlib.h"
#include "tusb.h"

static NgBox box;

static void to_pc(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    while (len > 0) {
        uint32_t n = tud_cdc_write(data, len);
        data += n;
        len -= n;
        tud_cdc_write_flush();
        if (n == 0) {
            tud_task(); /* let USB take what is queued */
        }
    }
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
    (void)itf;
    (void)rts;
    ngbox_dtr(&box, dtr);
}

void tud_cdc_line_coding_cb(uint8_t itf, cdc_line_coding_t const *coding)
{
    (void)itf;
    if (ngbox_passing(&box)) {
        ngbox_link_baud(coding->bit_rate);
    }
}

int main(void)
{
    static uint8_t buf[512];
    board_init();
    ngbox_init(&box, ngbox_link_init(), to_pc, 0);
    tusb_init();
    for (;;) {
        tud_task();
        if (tud_cdc_available()) {
            uint32_t n = tud_cdc_read(buf, sizeof buf);
            ngbox_feed(&box, buf, n);
        }
        if (ngbox_passing(&box)) {
            int n = ngbox_link_fbus_rx(buf, (int)sizeof buf);
            if (n > 0) {
                to_pc(0, buf, (uint32_t)n);
            }
        }
    }
}
