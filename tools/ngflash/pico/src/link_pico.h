/* ngbox: the Pico's phone side (link_pico.c). */
#ifndef NGBOX_LINK_PICO_H
#define NGBOX_LINK_PICO_H

#include <stdint.h>

#include "box.h"

/* Sets up the pins and returns the phone link for ngbox_init. */
const NgLink *ngbox_link_init(void);
/* The FBUS UART's rate, from the PC's serial settings in pass-through. */
void ngbox_link_baud(uint32_t baud);
/* Bytes the phone sent on FBUS, without waiting; returns how many. */
int ngbox_link_fbus_rx(uint8_t *data, int max);
/* The phone's supply voltage in mV (ADC through the divider). */
uint32_t ngbox_link_vbat_mv(void);

#endif
