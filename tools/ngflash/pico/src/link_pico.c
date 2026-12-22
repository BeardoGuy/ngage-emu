/* ngbox: the phone side on a Raspberry Pi Pico (wiring: docs/PICO-BOX.md).
 *
 * UNVERIFIED. What the Twister does on the wires for each command has not
 * been recorded yet. Everything here is the best guess from the USB
 * capture, the NEM-4 cable schematic and the phone's own documents, and
 * every guessed value sits in ngbox_cfg below, so the logic-analyser
 * capture (docs/PICO-BOX.md, "Capture plan") only has to change numbers
 * there and, for the boot ROM wake-up, the one function boot_hello. Do not
 * expect it to flash a phone before that.
 *
 * The parts that are certain: the cable's lines (FBUS TX/RX crossed, MBUS,
 * VPP, IBI through 3.3K onto BSI, BSI 68K to ground for service mode,
 * Vbat from the box), and that the box's FBUS pass-through after 0x66 is a
 * plain UART at the PC's rate (docs/FLASHING.md, 12.4). */
#include "link_pico.h"
#include "box.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "pico/stdlib.h"

/* Guessed values: each one is to be measured on the Twister. */
static const struct
{
    uint32_t boot_baud;     /* FBUS rate for the boot ROM [HYP] */
    uint32_t pass_baud;     /* FBUS rate in pass-through, until the PC sets one */
    uint32_t off_ms;        /* supply off before 0x67 switches it on [HYP] */
    uint32_t settle_ms;     /* supply on to IBI pulse [HYP] */
    uint32_t ibi_ms;        /* IBI pulse length [HYP] */
    uint32_t hello_wait_ms; /* IBI pulse to the boot ROM hello [HYP] */
    uint32_t answer_ms;     /* how long to wait for a phone answer */
    int mbus_low_at_boot;   /* hold MBUS low while the phone starts [HYP] */
} ngbox_cfg = {
    115200,
    115200,
    200,
    50,
    20,
    100,
    1500,
    1,
};

/* Pins (docs/PICO-BOX.md, "Pico pins") */
#define PIN_FBUS_TX 0  /* UART0 TX -> divider -> phone RxD */
#define PIN_FBUS_RX 1  /* UART0 RX <- phone TxD */
#define PIN_MBUS    2  /* open drain: low or released */
#define PIN_IBI     3  /* high: 3.3K onto BSI; else input */
#define PIN_VBAT_EN 4  /* regulator enable for the phone's supply */
#define PIN_VPP     5  /* not driven: NEM-4's AMD flash needs no VPP */
#define PIN_LED     25 /* on while the phone is powered */
#define ADC_VBAT    0  /* GPIO26, Vbat through a 100K/100K divider */
#define FBUS        uart0

static uint8_t status_byte = 0xC3; /* [HYP] idle, as after power-on */

static void mbus(int low)
{
    /* MBUS has its pull-up in the phone: drive low or let go */
    gpio_set_dir(PIN_MBUS, low ? GPIO_OUT : GPIO_IN);
}

static void ibi_pulse(void)
{
    gpio_put(PIN_IBI, 1);
    gpio_set_dir(PIN_IBI, GPIO_OUT);
    sleep_ms(ngbox_cfg.ibi_ms);
    gpio_set_dir(PIN_IBI, GPIO_IN);
}

static void supply(int on)
{
    gpio_put(PIN_VBAT_EN, on ? 1 : 0);
    gpio_put(PIN_LED, on ? 1 : 0);
}

static uint32_t fbus_read(uint8_t *data, uint32_t len, uint32_t ms)
{
    uint32_t got = 0;
    absolute_time_t end = make_timeout_time_ms(ms);
    while (got < len && absolute_time_diff_us(get_absolute_time(), end) > 0) {
        if (uart_is_readable(FBUS)) {
            data[got++] = (uint8_t)uart_getc(FBUS);
        }
    }
    return got;
}

static void l_power_on(void *ctx)
{
    (void)ctx;
    supply(0);
    sleep_ms(ngbox_cfg.off_ms);
    if (ngbox_cfg.mbus_low_at_boot) {
        mbus(1);
    }
    supply(1);
    sleep_ms(ngbox_cfg.settle_ms);
    ibi_pulse();
    status_byte = 0xC3;
}

static void l_line(void *ctx, uint8_t value)
{
    (void)ctx;
    /* [HYP] 68 00 / 68 01 come in pairs around power changes; taken as
     * MBUS low / released until the capture says otherwise */
    mbus(value == 0);
}

/* The boot ROM wake-up. [HYP] throughout: the box gets 62 FF 02 93 and
 * the phone's answer is 92 00 82; taken here as the box sending the
 * three argument bytes on FBUS at boot_baud and the phone answering 0x92
 * and its ASIC ID. The capture replaces this function. */
static int l_boot_hello(void *ctx, const uint8_t *args, int nargs, uint16_t *asic)
{
    uint8_t r[3];
    (void)ctx;
    uart_set_baudrate(FBUS, ngbox_cfg.boot_baud);
    while (uart_is_readable(FBUS)) {
        (void)uart_getc(FBUS);
    }
    sleep_ms(ngbox_cfg.hello_wait_ms);
    uart_write_blocking(FBUS, args, (size_t)nargs);
    if (fbus_read(r, 3, ngbox_cfg.answer_ms) != 3 || r[0] != 0x92) {
        return 0;
    }
    mbus(0);
    *asic = (uint16_t)((r[1] << 8) | r[2]);
    status_byte = 0xE3;
    return 1;
}

static void l_send(void *ctx, uint8_t flags, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)flags; /* [HYP] 0x80 boot ROM, 0x0C loader, 0x21/0x22 algorithm */
    uart_write_blocking(FBUS, data, len);
}

static uint32_t l_read(void *ctx, uint8_t sel, uint8_t reg, uint8_t *data, uint32_t len)
{
    (void)ctx;
    (void)sel;
    (void)reg; /* [HYP] 77 00 FF and 77 FF 80 both read the phone's FBUS */
    return fbus_read(data, len, ngbox_cfg.answer_ms);
}

static uint8_t l_status(void *ctx)
{
    (void)ctx;
    /* [HYP] the real box's status follows the phone's handshake (C3 after
     * power-on, A3 busy, E3 ready, 83 algorithm running); it is not known
     * which line it reads. Bit 0x40 set means "ready" to ngflash. */
    return status_byte;
}

static int l_program(void *ctx, const uint8_t *header, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    /* [HYP] the block as in the file, header then data */
    uart_write_blocking(FBUS, header, 10);
    uart_write_blocking(FBUS, data, len);
    return 1;
}

static void l_fbus_tx(void *ctx, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    uart_write_blocking(FBUS, data, len);
}

static const NgLink link = {
    0,
    l_power_on,
    l_line,
    l_boot_hello,
    l_send,
    l_read,
    l_status,
    l_program,
    l_fbus_tx,
};

const NgLink *ngbox_link_init(void)
{
    uart_init(FBUS, ngbox_cfg.pass_baud);
    gpio_set_function(PIN_FBUS_TX, GPIO_FUNC_UART);
    gpio_set_function(PIN_FBUS_RX, GPIO_FUNC_UART);
    gpio_init(PIN_MBUS);
    gpio_put(PIN_MBUS, 0); /* only ever driven low */
    gpio_set_dir(PIN_MBUS, GPIO_IN);
    gpio_init(PIN_IBI);
    gpio_set_dir(PIN_IBI, GPIO_IN);
    gpio_init(PIN_VPP);
    gpio_set_dir(PIN_VPP, GPIO_IN);
    gpio_init(PIN_VBAT_EN);
    gpio_set_dir(PIN_VBAT_EN, GPIO_OUT);
    gpio_init(PIN_LED);
    gpio_set_dir(PIN_LED, GPIO_OUT);
    supply(0);
    adc_init();
    adc_gpio_init(26 + ADC_VBAT);
    return &link;
}

void ngbox_link_baud(uint32_t baud)
{
    uart_set_baudrate(FBUS, baud);
}

int ngbox_link_fbus_rx(uint8_t *data, int max)
{
    int n = 0;
    while (n < max && uart_is_readable(FBUS)) {
        data[n++] = (uint8_t)uart_getc(FBUS);
    }
    return n;
}

uint32_t ngbox_link_vbat_mv(void)
{
    /* 12-bit ADC, 3.3 V reference, divider halves Vbat */
    adc_select_input(ADC_VBAT);
    return (uint32_t)adc_read() * 3300u * 2u / 4095u;
}
