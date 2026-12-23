/*
 * usb_device.h - USB device stack startup (CDC virtual COM).
 */
#ifndef __USB_DEVICE_H
#define __USB_DEVICE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "usbd_def.h"

extern USBD_HandleTypeDef USBD_Device;

/*
 * Force a connect pulse, initialize the USB device library and start
 * enumeration. Call once after the 48 MHz USB clock is available.
 */
void MX_USB_DEVICE_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* __USB_DEVICE_H */
