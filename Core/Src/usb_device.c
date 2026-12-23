/*
 * usb_device.c - Top-level USB device stack startup.
 */
#include "main.h"
#include "usb_device.h"
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"

USBD_HandleTypeDef USBD_Device;

/*
 * The board has a fixed 1.5 k pull-up on USB_DP, so the host may already
 * have tried (and failed) to enumerate the board while the previous
 * firmware was running / during reset. Force a clean disconnect->connect
 * cycle by driving the DP/DM lines low and power-cycling the USB
 * transceiver before bringing the stack up. Based on the proven sequence
 * in the ALIENTEK M48Z-M3 USB virtual COM example.
 */
static void USB_ForceReconnect(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USB_CLK_ENABLE();

    /* Drive both lines low: SE0 / explicit disconnect state. */
    GPIO_InitStruct.Pin   = GPIO_PIN_11 | GPIO_PIN_12;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_11 | GPIO_PIN_12, GPIO_PIN_RESET);

    /* Power down the USB transceiver while the lines are held low. */
    USB->CNTR |= (uint16_t)USB_CNTR_PDWN;
    HAL_Delay(200U);

    /* Power the transceiver back up; the pins are switched to USB AF
     * input mode inside HAL_PCD_MspInit() during USBD_Init(). */
    USB->CNTR &= (uint16_t)(~USB_CNTR_PDWN);
    HAL_Delay(100U);
}

void MX_USB_DEVICE_Init(void)
{
    USB_ForceReconnect();

    /* Init device library: core + descriptors + CDC class + interface. */
    USBD_Init(&USBD_Device, &VCP_Desc, 0U);
    USBD_RegisterClass(&USBD_Device, USBD_CDC_CLASS);
    USBD_CDC_RegisterInterface(&USBD_Device, &USBD_CDC_fops);
    USBD_Start(&USBD_Device);
}
