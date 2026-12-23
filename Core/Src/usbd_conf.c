/*
 * usbd_conf.c - USB Device Library low-level driver glue (PCD <-> USBD core)
 *
 * Hardware: STM32F103C8T6 native USB FS peripheral, PA11 = USB_DM,
 * PA12 = USB_DP. The M48Z-M3 board routes the on-board USB Slave socket
 * directly to these pins (D+ has the board-mounted 1.5 k pull-up).
 *
 * Adapted from the STM32CubeF1 V1.8.0 CDC_Standalone example.
 */
#include "main.h"
#include "usbd_core.h"
#include "usbd_def.h"
#include "usbd_cdc.h"
#include "stm32f1xx_hal_pcd.h"

/* Single PCD handle, referenced by USB_LP_CAN1_RX0_IRQHandler in it.c */
PCD_HandleTypeDef hpcd_USB_FS;

/* ------------------------------------------------------------------ */
/* PCD MSP                                                            */
/* ------------------------------------------------------------------ */

void HAL_PCD_MspInit(PCD_HandleTypeDef *hpcd)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    (void)hpcd;

    __HAL_RCC_GPIOA_CLK_ENABLE();

    /* USB DM/DP pins: on STM32F1 the USB pads are connected to the
     * transceiver when the USB peripheral is enabled; configure them
     * as alternate-function inputs (canonical CubeF1 setting). */
    GPIO_InitStruct.Pin   = GPIO_PIN_11 | GPIO_PIN_12;
    GPIO_InitStruct.Mode  = GPIO_MODE_AF_INPUT;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    __HAL_RCC_USB_CLK_ENABLE();

    /* USB shares the USB_LP/CAN1_RX0 interrupt line on STM32F103.
     * Priority 5 keeps it below the WS2812 DMA IRQ (preempt 1) and
     * the USART1 CLI IRQ (preempt 2). */
    HAL_NVIC_SetPriority(USB_LP_CAN1_RX0_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
}

void HAL_PCD_MspDeInit(PCD_HandleTypeDef *hpcd)
{
    (void)hpcd;
    __HAL_RCC_USB_CLK_DISABLE();
    HAL_NVIC_DisableIRQ(USB_LP_CAN1_RX0_IRQn);
}

/* ------------------------------------------------------------------ */
/* PCD callbacks -> USBD library                                      */
/* ------------------------------------------------------------------ */

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_SetupStage((USBD_HandleTypeDef *)hpcd->pData,
                       (uint8_t *)hpcd->Setup);
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    USBD_LL_DataOutStage((USBD_HandleTypeDef *)hpcd->pData, epnum,
                         hpcd->OUT_ep[epnum].xfer_buff);
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    USBD_LL_DataInStage((USBD_HandleTypeDef *)hpcd->pData, epnum,
                        hpcd->IN_ep[epnum].xfer_buff);
}

void HAL_PCD_SOFCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_SOF((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_SetSpeed((USBD_HandleTypeDef *)hpcd->pData, USBD_SPEED_FULL);
    USBD_LL_Reset((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_Suspend((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_Resume((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_ISOOUTIncompleteCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    USBD_LL_IsoOUTIncomplete((USBD_HandleTypeDef *)hpcd->pData, epnum);
}

void HAL_PCD_ISOINIncompleteCallback(PCD_HandleTypeDef *hpcd, uint8_t epnum)
{
    USBD_LL_IsoINIncomplete((USBD_HandleTypeDef *)hpcd->pData, epnum);
}

void HAL_PCD_ConnectCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_DevConnected((USBD_HandleTypeDef *)hpcd->pData);
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *hpcd)
{
    USBD_LL_DevDisconnected((USBD_HandleTypeDef *)hpcd->pData);
}

/* ------------------------------------------------------------------ */
/* USBD library LL interface -> PCD                                  */
/* ------------------------------------------------------------------ */

USBD_StatusTypeDef USBD_LL_Init(USBD_HandleTypeDef *pdev)
{
    hpcd_USB_FS.Instance               = USB;
    hpcd_USB_FS.Init.dev_endpoints      = 8;
    hpcd_USB_FS.Init.phy_itface        = PCD_PHY_EMBEDDED;
    hpcd_USB_FS.Init.speed             = PCD_SPEED_FULL;
    hpcd_USB_FS.Init.low_power_enable  = 0;

    hpcd_USB_FS.pData = pdev;
    pdev->pData       = &hpcd_USB_FS;

    if (HAL_PCD_Init(&hpcd_USB_FS) != HAL_OK) {
        Error_Handler();
    }

    /* Packet Memory Area layout (512 bytes total on STM32F103 USB) */
    HAL_PCDEx_PMAConfig(pdev->pData, 0x00,        PCD_SNG_BUF, 0x40);
    HAL_PCDEx_PMAConfig(pdev->pData, 0x80,        PCD_SNG_BUF, 0x80);
    HAL_PCDEx_PMAConfig(pdev->pData, CDC_IN_EP,   PCD_SNG_BUF, 0xC0);
    HAL_PCDEx_PMAConfig(pdev->pData, CDC_OUT_EP,  PCD_SNG_BUF, 0x110);
    HAL_PCDEx_PMAConfig(pdev->pData, CDC_CMD_EP,  PCD_SNG_BUF, 0x100);

    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_DeInit(USBD_HandleTypeDef *pdev)
{
    (void)HAL_PCD_DeInit((PCD_HandleTypeDef *)pdev->pData);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_Start(USBD_HandleTypeDef *pdev)
{
    (void)HAL_PCD_Start((PCD_HandleTypeDef *)pdev->pData);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_Stop(USBD_HandleTypeDef *pdev)
{
    (void)HAL_PCD_Stop((PCD_HandleTypeDef *)pdev->pData);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef *pdev,
                                  uint8_t ep_addr, uint8_t ep_type,
                                  uint16_t ep_mps)
{
    (void)HAL_PCD_EP_Open((PCD_HandleTypeDef *)pdev->pData,
                          ep_addr, ep_mps, ep_type);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    (void)HAL_PCD_EP_Close((PCD_HandleTypeDef *)pdev->pData, ep_addr);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_FlushEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    (void)HAL_PCD_EP_Flush((PCD_HandleTypeDef *)pdev->pData, ep_addr);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_StallEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    (void)HAL_PCD_EP_SetStall((PCD_HandleTypeDef *)pdev->pData, ep_addr);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_ClearStallEP(USBD_HandleTypeDef *pdev,
                                        uint8_t ep_addr)
{
    (void)HAL_PCD_EP_ClrStall((PCD_HandleTypeDef *)pdev->pData, ep_addr);
    return USBD_OK;
}

uint8_t USBD_LL_IsStallEP(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    PCD_HandleTypeDef *hpcd = (PCD_HandleTypeDef *)pdev->pData;

    if ((ep_addr & 0x80U) == 0x80U) {
        return hpcd->IN_ep[ep_addr & 0x7FU].is_stall;
    }
    return hpcd->OUT_ep[ep_addr & 0x7FU].is_stall;
}

USBD_StatusTypeDef USBD_LL_SetUSBAddress(USBD_HandleTypeDef *pdev,
                                         uint8_t dev_addr)
{
    (void)HAL_PCD_SetAddress((PCD_HandleTypeDef *)pdev->pData, dev_addr);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef *pdev,
                                    uint8_t ep_addr, uint8_t *pbuf,
                                    uint16_t size)
{
    (void)HAL_PCD_EP_Transmit((PCD_HandleTypeDef *)pdev->pData,
                              ep_addr, pbuf, size);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef *pdev,
                                          uint8_t ep_addr, uint8_t *pbuf,
                                          uint16_t size)
{
    (void)HAL_PCD_EP_Receive((PCD_HandleTypeDef *)pdev->pData,
                             ep_addr, pbuf, size);
    return USBD_OK;
}

uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef *pdev, uint8_t ep_addr)
{
    return (uint32_t)HAL_PCD_EP_GetRxCount((PCD_HandleTypeDef *)pdev->pData,
                                           ep_addr);
}

void USBD_LL_Delay(uint32_t Delay)
{
    HAL_Delay(Delay);
}

/* ------------------------------------------------------------------ */
/* Static memory allocation for the CDC class handle                  */
/* ------------------------------------------------------------------ */

void *USBD_static_malloc(uint32_t size)
{
    /* 160 x 4 = 640 bytes; USBD_CDC_HandleTypeDef is about 540 bytes. */
    static uint32_t mem[160];
    (void)size;
    return (void *)mem;
}

void USBD_static_free(void *p)
{
    (void)p;
}
