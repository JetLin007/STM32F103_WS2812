/*
 * usbd_cdc_if.h - CDC class interface: RX feeds the shared CLI parser,
 * TX is used by the CLI output layer.
 */
#ifndef __USBD_CDC_IF_H
#define __USBD_CDC_IF_H

#ifdef __cplusplus
extern "C" {
#endif

#include "usbd_cdc.h"

extern USBD_CDC_ItfTypeDef USBD_CDC_fops;

/* 1 when the device is configured and the CDC handle is ready. */
uint8_t CDC_IsReady(void);

/*
 * Returns 1 once when the host opens the COM port (DTR rising edge),
 * then automatically clears the event. Used to print the banner when a
 * serial assistant connects after power-up.
 */
uint8_t CDC_TakeOpenEvent(void);

/*
 * Blocking transmit of len bytes over CDC, split into full-speed 64-byte
 * packets. Call from main-loop context only (never from an ISR).
 * Returns the number of bytes accepted.
 */
uint16_t CDC_Write(const uint8_t *buf, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* __USBD_CDC_IF_H */
