/* USB descriptors for ngbox: one CDC serial port. Raspberry Pi's vendor
 * ID with the product ID its SDK uses for a Pico serial port; ngflash
 * finds the port by the product string "ngbox". */
#include "tusb.h"

#define NGBOX_VID 0x2E8A
#define NGBOX_PID 0x000A

static tusb_desc_device_t const device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = NGBOX_VID,
    .idProduct = NGBOX_PID,
    .bcdDevice = 0x0001,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

uint8_t const *tud_descriptor_device_cb(void)
{
    return (uint8_t const *)&device;
}

enum
{
    ITF_CDC = 0,
    ITF_CDC_DATA,
    ITF_TOTAL
};

#define EP_NOTIF 0x81
#define EP_OUT   0x02
#define EP_IN    0x82
#define CONF_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)

static uint8_t const configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_TOTAL, 0, CONF_LEN, 0x00, 100),
    TUD_CDC_DESCRIPTOR(ITF_CDC, 4, EP_NOTIF, 8, EP_OUT, EP_IN, 64),
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return configuration;
}

static char const *const strings[] = {
    "", /* 0: language, handled below */
    "ngage-emu",
    "ngbox",
    "0001",
    "ngbox FBUS",
};

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static uint16_t desc[32];
    uint8_t n;
    (void)langid;
    if (index == 0) {
        desc[1] = 0x0409;
        n = 1;
    } else {
        char const *s;
        if (index >= sizeof strings / sizeof strings[0]) {
            return 0;
        }
        s = strings[index];
        for (n = 0; s[n] && n < 31; n++) {
            desc[1 + n] = (uint16_t)s[n];
        }
    }
    desc[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * n + 2));
    return desc;
}
