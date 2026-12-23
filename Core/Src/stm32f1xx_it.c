/*
 * stm32f1xx_it.c - interrupt handlers
 */
#include "stm32f1xx_it.h"
#include "key.h"

/* Defined in stm32f1xx_hal_msp.c */
extern DMA_HandleTypeDef hdma_tim3_ch1;

/* Defined in main.c */
extern UART_HandleTypeDef huart1;

/* Defined in usbd_conf.c */
extern PCD_HandleTypeDef hpcd_USB_FS;

void NMI_Handler(void)
{
    while (1) {
    }
}

void HardFault_Handler(void)
{
    while (1) {
    }
}

void MemManage_Handler(void)
{
    while (1) {
    }
}

void BusFault_Handler(void)
{
    while (1) {
    }
}

void UsageFault_Handler(void)
{
    while (1) {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    static uint16_t heartbeat_div = 0;

    HAL_IncTick();
    KEY_Tick();   /* divides 1 ms SysTick into the original 10 ms key scan */

    /* 500 ms heartbeat on PA8 (board LED0): proves the firmware is running
     * even when the LED panel/wiring is faulty. */
    if (++heartbeat_div >= 500u) {
        heartbeat_div = 0;
        HAL_GPIO_TogglePin(HEARTBEAT_GPIO_Port, HEARTBEAT_Pin);
    }
}

/* TIM3_CH1 DMA is wired to DMA1 Channel6 on STM32F103 */
void DMA1_Channel6_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch1);
}

/* USART1 command line (PA9/PA10) */
void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}

/* USB CDC virtual COM (PA11/PA12). On STM32F103 USB low-priority shares
 * the vector with CAN1 RX0; the startup file names it USB_LP_CAN1_RX0. */
void USB_LP_CAN1_RX0_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&hpcd_USB_FS);
}
